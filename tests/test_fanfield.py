"""End-to-end tests; all generated inputs/outputs stay in a temporary directory."""

import csv
import json
import itertools
import math
from pathlib import Path
import random
import re
import subprocess
import sys
import tempfile
import unittest
from plan_checks import validate_plan


BINARY = str(Path(sys.argv.pop(1)).resolve())
ROOT = Path(__file__).resolve().parents[1]


def portal(guid, lat, lng):
    return {"guid": guid, "label": guid, "latlng": f"{lat:.12f},{lng:.12f}"}


def document(anchor, candidates):
    return {"portals": {
        "idA": {"bkmrk": {"anchor": anchor}},
        "idOthers": {"bkmrk": {str(i): p for i, p in enumerate(candidates)}},
    }}


def maxfield_row(name, lat, lng, keys=None, sbul=False):
    row = f"{name}; https://intel.ingress.com/intel?ll=10,20&z=17&pll={lat},{lng}"
    if keys is not None:
        row += f"; {keys}"
    if sbul:
        row += "; SBUL"
    return row


def destination(lat, lng, bearing, distance_degrees):
    lat, lng, bearing, distance = map(math.radians, (lat, lng, bearing, distance_degrees))
    target_lat = math.asin(math.sin(lat) * math.cos(distance) +
                           math.cos(lat) * math.sin(distance) * math.cos(bearing))
    target_lng = lng + math.atan2(math.sin(bearing) * math.sin(distance) * math.cos(lat),
                                 math.cos(distance) - math.sin(lat) * math.sin(target_lat))
    return math.degrees(target_lat), (math.degrees(target_lng) + 180) % 360 - 180


class FanFieldTests(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.addCleanup(self.directory.cleanup)
        self.cwd = Path(self.directory.name)

    def run_plan(self, data, *options, success=True):
        path = self.cwd / "portal.txt"
        path.write_text(data if isinstance(data, str) else json.dumps(data, ensure_ascii=False), encoding="utf-8")
        output = self.cwd / "fan-result.txt"
        for path in [output, *(self.cwd / name for name in (
                "agent_assignments.txt", "agent_1_assignment.txt", "agent_assignments.csv"))]:
            if path.exists():
                path.unlink()
        process = subprocess.run([BINARY, "--input", "portal.txt", *options], cwd=self.cwd, capture_output=True,
                                 encoding="utf-8", errors="replace", timeout=10)
        if not success:
            self.assertNotEqual(process.returncode, 0, process.stdout)
            self.assertFalse(output.exists())
            return process.stderr
        self.assertEqual(process.returncode, 0, process.stderr)
        sections = output.read_text(encoding="utf-8").strip().split("\n\n")
        self.assertEqual(len(sections), 3)
        parsed = {}
        for section in sections:
            name, value = section.split("\n", 1)
            parsed[name] = json.loads(value)
        return parsed

    def assert_overlay_files(self, result):
        plan = result["Plan JSON:"]
        portals = {p["ref"]: p for p in plan["portals"]}
        self.assertEqual(len({p["number"] for p in portals.values()}), len(portals))
        self.assertEqual(portals[plan["anchorRef"]]["number"], plan["anchorInputId"] if plan["inputFormat"] == "maxfield" else 0)
        expected = [[str(s["step"]), "1", str(portals[s["from"]]["number"]),
                     portals[s["from"]]["name"], str(portals[s["to"]]["number"]),
                     portals[s["to"]]["name"]] for s in plan["steps"]]
        with (self.cwd / "agent_assignments.csv").open(encoding="utf-8", newline="") as stream:
            rows = list(csv.reader(stream))
        self.assertEqual(rows[0], ["LinkNum", "Agent", "OriginNum", "OriginName", "DestinationNum", "DestinationName"])
        self.assertEqual(rows[1:], expected)
        origin = re.compile(r"^\s*(\d+)\s*;\s*(\d+)\s*;\s*(\d+)\s*;\s*(.*?)\s*$")
        destination = re.compile(r"^\s*;\s*(\d+)\s*:\s*(.*?)\s*$")
        for name in ["agent_assignments.txt", "agent_1_assignment.txt"]:
            parsed = []
            pending = None
            for line in (self.cwd / name).read_text(encoding="utf-8").splitlines():
                match = origin.match(line)
                if match:
                    pending = list(match.groups())
                    continue
                match = destination.match(line)
                if match and pending:
                    parsed.append(pending + list(match.groups()))
                    pending = None
            self.assertEqual(parsed, expected)

    def assert_geometry(self, result, anchor_guid=None, count=None):
        # Independent replay: validate geometry, the mandatory star, gameplay
        # field creation, capacity, keys and the reported AP certificate.
        plan = result["Plan JSON:"]
        if anchor_guid is not None:
            self.assertEqual(plan["anchorGuid"], anchor_guid)
        if count is not None:
            self.assertEqual(plan["fieldCount"], count)
        anchor = plan["anchorRef"]
        portals = {p["ref"]: p for p in plan["portals"]}
        self.assertEqual(len(portals), plan["inputPortalCount"])
        self.assertEqual(plan["selectedPortalCount"], len(portals))
        self.assertTrue(all(p["selected"] for p in portals.values()))
        self.assertTrue(plan["allPortalsConnectedToAnchor"])
        self.assertEqual(plan["mandatoryAnchorLinkCount"], len(portals) - 1)
        self.assertEqual(set(plan["portalOrder"]), set(portals) - {anchor})
        positions = {k: tuple(map(float, p["latlng"].split(","))) for k, p in portals.items()}
        lat0, lng0 = map(math.radians, positions[anchor])
        projected = {}
        for guid, position in positions.items():
            lat, lng = map(math.radians, position)
            delta = lng - lng0
            denom = math.sin(lat0) * math.sin(lat) + math.cos(lat0) * math.cos(lat) * math.cos(delta)
            projected[guid] = (math.cos(lat) * math.sin(delta) / denom,
                               (math.cos(lat0) * math.sin(lat) - math.sin(lat0) * math.cos(lat) * math.cos(delta)) / denom)
        scale = max(math.hypot(*p) for p in projected.values())
        projected = {k: (x / scale, y / scale) for k, (x, y) in projected.items()}

        def orient(a, b, c):
            ax, ay = projected[a]
            bx, by = projected[b]
            cx, cy = projected[c]
            return (bx - ax) * (cy - ay) - (by - ay) * (cx - ax)

        def inside(triangle, p):
            a, b, c = triangle
            signs = [orient(a, b, p), orient(b, c, p), orient(c, a, p)]
            return min(signs) > 1e-10 or max(signs) < -1e-10

        def distance(a, b):
            lat1, lng1 = map(math.radians, positions[a])
            lat2, lng2 = map(math.radians, positions[b])
            v = math.sin((lat1-lat2)/2)**2 + math.cos(lat1)*math.cos(lat2)*math.sin((lng1-lng2)/2)**2
            return 6371008.8 * 2 * math.asin(min(1, math.sqrt(v)))

        def key(a, b):
            return tuple(sorted((a, b)))

        graph = {key(s["from"], s["to"]) for s in plan["existingLinks"]}
        outgoing = {p: 0 for p in portals}
        for s in plan["existingLinks"]:
            outgoing[s["from"]] += 1
        fields = {tuple(sorted((a, b, c))) for a, b, c in itertools.combinations(portals, 3)
                  if all(key(x, y) in graph for x, y in ((a, b), (b, c), (a, c))) and abs(orient(a, b, c)) > 1e-10}
        self.assertEqual(len(fields), plan["existingFieldCount"])
        initial_count = len(fields)
        keys = {}
        for number, step in enumerate(plan["steps"], 1):
            a, b = step["from"], step["to"]
            self.assertEqual(step["step"], number)
            self.assertNotIn(key(a, b), graph)
            self.assertTrue(distance(a, b) < 2000 or not any(inside(f, a) for f in fields), step)
            choices = [c for c in portals if key(a, c) in graph and key(b, c) in graph]
            made = []
            for sign in (-1, 1):
                side = [c for c in choices if sign * orient(a, b, c) > 1e-10]
                if side:
                    c = max(side, key=lambda c: abs(orient(a, b, c)))
                    made.append(tuple(sorted((a, b, c))))
            self.assertEqual(step["fieldCount"], len(made))
            self.assertEqual(step["closesField"], bool(made))
            self.assertEqual(step["ap"], 313 + 1250 * len(made))
            self.assertTrue(fields.isdisjoint(made))
            fields.update(made)
            outgoing[a] += 1
            keys[b] = keys.get(b, 0) + 1
            graph.add(key(a, b))
        self.assertTrue(all(key(anchor, p) in graph for p in portals if p != anchor))
        self.assertEqual(plan["keyRequirements"], keys)
        self.assertEqual(plan["linkCount"], len(plan["steps"]))
        self.assertEqual(plan["newFieldCount"], len(fields) - initial_count)
        self.assertEqual(plan["fieldCount"], len(fields))
        self.assertEqual({tuple(sorted(f)) for f in plan["fields"]}, fields)
        self.assertEqual(plan["ap"], 313 * len(plan["steps"]) + 1250 * plan["newFieldCount"])
        self.assertEqual(plan["apGap"], plan["apUpperBound"] - plan["ap"])
        self.assertGreaterEqual(plan["apGap"], 0)
        self.assertEqual(plan["optimal"], plan["apGap"] == 0)
        for ref, p in portals.items():
            self.assertLessEqual(outgoing[ref], 24 if p["sbul"] else 8)
            self.assertEqual(p["keysRequired"], keys.get(ref, 0))
            self.assertEqual(p["keysToFarm"], max(0, keys.get(ref, 0) - p["keysAvailable"]))
        lines = result["DrawTools JSON:"]
        self.assertEqual(len(lines), len(graph))
        for line, step in zip(lines, [*plan["existingLinks"], *plan["steps"]]):
            self.assertEqual(line["type"], "polyline")
            self.assertEqual([(p["lat"], p["lng"]) for p in line["latLngs"]], [positions[step["from"]], positions[step["to"]]])
        for a, b in graph:
            for c, d in graph:
                if len({a, b, c, d}) == 4:
                    self.assertFalse(orient(a, b, c)*orient(a, b, d) < -1e-18 and orient(c, d, a)*orient(c, d, b) < -1e-18, (a, b, c, d))
            for c in portals:
                if c in (a, b) or abs(orient(a, b, c)) > 1e-10:
                    continue
                ax, ay = projected[a]
                bx, by = projected[b]
                cx, cy = projected[c]
                self.assertGreaterEqual((cx-ax)*(cx-bx)+(cy-ay)*(cy-by), -1e-10)

    def test_sample_and_custom_paths(self):
        sample = json.loads((ROOT / "src/FanField/fan-portal-sample.txt").read_text(encoding="utf-8"))
        result = self.run_plan(sample, "--input", "portal.txt", "--output", "fan-result.txt")
        self.assert_geometry(result, "sample-anchor", 3)
        self.assert_overlay_files(result)

    def test_walking_route_collects_keys_preserves_ap_and_improves_distance(self):
        source=(ROOT/"src/FanField/maxfield-ap-sample.txt").read_text(encoding="utf-8")
        result=self.run_plan(source,"--anchor-id","0","--start-id","1")
        plan=result["Plan JSON:"]
        validate_plan(self,plan,self.cwd)
        self.assertEqual(plan["ap"],6878)
        self.assertEqual(plan["walkingRoute"]["visits"][0]["inputId"],1)
        self.assertLess(plan["walkingRoute"]["distanceKm"],plan["walkingRoute"]["baselineDistanceKm"]*.99)
        self.assert_overlay_files(result)
        # The report itself is a common Portal input, even without GUIDs.
        again=self.run_plan(plan,"--anchor-id","0","--start-id","1")
        validate_plan(self,again["Plan JSON:"],self.cwd)
        self.assertEqual(again["Plan JSON:"]["ap"],plan["ap"])

    def test_walking_projection_keeps_valid_wide_anchor_hemisphere(self):
        data=document(portal("a",0,0),[portal("east",0,89),portal("near_east",1,88),portal("west",0,-89)])
        result=self.run_plan(data)
        self.assert_geometry(result,"a")
        validate_plan(self,result["Plan JSON:"],self.cwd)

    def test_overlay_names_and_csv_escaping(self):
        a, b, c = portal("a", 0, 0), portal("b", 1, 0), portal("c", 0, 1)
        a["label"] = ' 同名, "锚点" ; '
        b["label"] = a["label"]
        c["label"] = ' 第一行\r\n第二行\t第三行\u0085第四行\u2028第五行\u2029 '
        result = self.run_plan(document(a, [b, c]))
        self.assert_overlay_files(result)
        names = {p["guid"]: p["name"] for p in result["Plan JSON:"]["portals"]}
        self.assertEqual(names["a"], '同名, "锚点" ;')
        self.assertEqual(names["b"], names["a"])
        self.assertEqual(names["c"], "第一行 第二行 第三行 第四行 第五行")
        c["label"] = " \n\t "
        result = self.run_plan(document(a, [b, c]))
        self.assert_overlay_files(result)
        self.assertEqual(next(p["name"] for p in result["Plan JSON:"]["portals"] if p["guid"] == "c"), "c")

    def test_custom_directory_and_reserved_report_names(self):
        data = document(portal("a", 0, 0), [portal("b", 1, 0), portal("c", 0, 1)])
        directory = self.cwd / "separate plan"
        directory.mkdir()
        (self.cwd / "portal.txt").write_text(json.dumps(data), encoding="utf-8")
        process = subprocess.run([BINARY, "--input", "portal.txt", "--output", str(directory / "report.txt")], cwd=self.cwd,
                                 capture_output=True, timeout=10)
        self.assertEqual(process.returncode, 0, process.stderr)
        self.assertEqual({p.name for p in directory.iterdir()}, {
            "report.txt", "agent_assignments.txt", "agent_1_assignment.txt", "agent_assignments.csv",
            "walking-route.txt", "walking-route.csv", "walking-route.drawtools.json"})
        self.assertFalse((self.cwd / "agent_assignments.csv").exists())
        for name in ["agent_assignments.txt", "agent_1_assignment.txt", "agent_assignments.csv"]:
            self.assertIn("reserved", self.run_plan(data, "--output", name, success=False))

    def test_explicit_anchor_in_any_folder_and_unicode(self):
        points = [portal("a", 0, 0), portal("b", 1, -1), portal("c", 1, 1)]
        points[0]["label"] = "固定锚点"
        data = {"portals": {"custom": {"bkmrk": {p["guid"]: p for p in points}}}}
        result = self.run_plan(data, "--anchor", "a")
        self.assert_geometry(result, "a", 1)
        self.assertEqual(result["Bookmarks JSON:"]["portals"]["idA"]["bkmrk"]["anchor"]["label"], "固定锚点")

    def test_same_ray_and_coincident_portals_cannot_be_silently_excluded(self):
        data = document(portal("a", 0, 0), [portal("near", 1, 0), portal("far", 2, 0),
                        portal("east", 0, 1), portal("overlap", 0, 0)])
        self.assertIn("All-Portal constraint", self.run_plan(data, success=False))
        data["portals"]["idOthers"]["bkmrk"].pop("3")
        self.assertIn("share an anchor ray", self.run_plan(data, success=False))

    def test_duplicate_guids_across_folders(self):
        a, b, c = portal("a", 0, 0), portal("b", 1, 0), portal("c", 0, 1)
        data = document(a, [a, b, c])
        result = self.run_plan(data)
        self.assert_geometry(result, "a", 1)
        self.assertEqual(result["Plan JSON:"]["inputPortalCount"], 3)
        data["portals"]["idOthers"]["bkmrk"]["0"] = portal("a", 2, 2)
        self.assertIn("Conflicting", self.run_plan(data, success=False))

    def test_full_circle_closes_the_rim_for_maximum_ap(self):
        result = self.run_plan(document(portal("a", 0, 0), [portal("n", 1, 0), portal("e", 0, 1),
                                    portal("s", -1, 0), portal("w", 0, -1)]))
        self.assert_geometry(result, "a", 4)
        self.assertEqual(result["Plan JSON:"]["ap"], 7504)
        self.assertTrue(result["Plan JSON:"]["optimal"])
        self.assertAlmostEqual(result["Plan JSON:"]["spanDegrees"], 270)

    def test_random_layouts_dateline_and_poles(self):
        rng = random.Random(20261202)
        for lat, lng in [(0, 179.99), (89.9, 0), (-89.9, 179.9), (45, -120), (0, 0)]:
            with self.subTest(anchor=(lat, lng)):
                candidates = [portal(f"p{i:02}", *destination(lat, lng, rng.uniform(0, 360), rng.uniform(.01, 3))) for i in range(32)]
                data = document(portal("a", lat, lng), candidates)
                result = self.run_plan(data)
                self.assert_geometry(result, "a")
                shuffled = candidates[:]
                rng.shuffle(shuffled)
                self.assertEqual(result, self.run_plan(document(portal("a", lat, lng), shuffled)))

    def test_nested_portals_gain_more_ap_than_the_old_adjacent_fan(self):
        result = self.run_plan(document(portal("a", 0, 0), [portal("b", .009, 0),
                                    portal("c", 0, .009), portal("d", .002, .002)]))
        self.assert_geometry(result, "a", 4)
        plan = result["Plan JSON:"]
        self.assertEqual(plan["linkCount"], 6)
        self.assertEqual(plan["ap"], 6878)
        self.assertTrue(plan["optimal"])
        self.assert_overlay_files(result)

    def test_small_layout_ap_matches_exhaustive_geometric_optimum(self):
        # Enumerate every noncrossing graph containing the mandatory star,
        # independently of the planner's triangulation and Euler bounds.
        rng = random.Random(20261208)
        for count in (4, 5, 6):
            for trial in range(4):
                xy = [(0., 0.)] + [(rng.uniform(-1, 1), rng.uniform(-1, 1)) for _ in range(count-1)]
                def turn(a, b, c):
                    ax, ay = xy[a]
                    bx, by = xy[b]
                    cx, cy = xy[c]
                    return (bx-ax)*(cy-ay)-(by-ay)*(cx-ax)
                def cross(e, f):
                    a, b = e
                    c, d = f
                    return len({a,b,c,d}) == 4 and turn(a,b,c)*turn(a,b,d) < 0 and turn(c,d,a)*turn(c,d,b) < 0
                star = {(0, p) for p in range(1, count)}
                optional = [e for e in itertools.combinations(range(1,count),2) if not any(cross(e,s) for s in star)]
                optimum = 0
                for mask in range(1 << len(optional)):
                    graph = star | {e for i,e in enumerate(optional) if mask & (1<<i)}
                    if any(cross(e,f) for e,f in itertools.combinations(graph,2)):
                        continue
                    triangles = sum(all(e in graph for e in itertools.combinations(t,2)) for t in itertools.combinations(range(count),3))
                    optimum = max(optimum, len(graph)*313 + triangles*1250)
                # Inverse gnomonic projection preserves the enumerated straight
                # lines exactly; all links here are shorter than 2000m.
                coords = [(math.degrees(math.atan2(y*.0001, math.sqrt(1+(x*.0001)**2))), math.degrees(math.atan(x*.0001))) for x,y in xy]
                data = document(portal("a", *coords[0]), [portal(f"p{i}", *p) for i,p in enumerate(coords[1:])])
                with self.subTest(count=count, trial=trial):
                    result = self.run_plan(data)
                    self.assert_geometry(result)
                    self.assertEqual(result["Plan JSON:"]["ap"], optimum)
                    self.assertTrue(result["Plan JSON:"]["optimal"])

    def test_retained_links_force_null_field_instead_of_overcounting_ap(self):
        rows = [maxfield_row("A", 0, 0), maxfield_row("B", .009, 0),
                maxfield_row("C", 0, .009), maxfield_row("D", .002, .002)]
        # Only A-B is missing; C and D are on the same side. Closing A-B
        # creates the largest field ABC, while ABD remains a null field.
        rows += [f"EXISTING_LINK; {a}; {b}" for a,b in ((0,2),(0,3),(1,2),(1,3),(2,3))]
        result = self.run_plan("\n".join(rows), "--anchor-id", "0")
        self.assert_geometry(result, count=3)
        plan = result["Plan JSON:"]
        self.assertEqual(plan["existingFieldCount"], 2)
        self.assertEqual(plan["newFieldCount"], 1)
        self.assertEqual(plan["ap"], 1563)
        self.assertEqual(plan["unavoidableNullFieldCount"], 1)
        self.assertTrue(plan["optimal"])

    def test_retained_subsets_match_exhaustive_execution_order_optimum(self):
        # A planar K4 with all links below 2000m has no capacity/distance
        # restrictions. Appending any omitted edge strictly adds AP, so an
        # optimum uses all six edges. Enumerate every order for every initial
        # edge subset to verify the actual game AP, including null fields.
        xy = [(0,0), (0,9), (9,0), (2,2)]
        edges = list(itertools.combinations(range(4),2))
        rows = [maxfield_row(str(i), y*.001, x*.001) for i,(x,y) in enumerate(xy)]
        def side(a,b,c):
            return (xy[b][0]-xy[a][0])*(xy[c][1]-xy[a][1])-(xy[b][1]-xy[a][1])*(xy[c][0]-xy[a][0])
        for mask in range((1<<len(edges))-1):
            retained = {e for i,e in enumerate(edges) if mask & (1<<i)}
            missing = [e for e in edges if e not in retained]
            max_fields = 0
            for order in itertools.permutations(missing):
                graph = set(retained)
                fields = 0
                for a,b in order:
                    signs = {1 if side(a,b,c) > 0 else -1 for c in range(4)
                             if tuple(sorted((a,c))) in graph and tuple(sorted((b,c))) in graph}
                    fields += len(signs)
                    graph.add((a,b))
                max_fields = max(max_fields, fields)
            text = "\n".join(rows + [f"EXISTING_LINK; {a}; {b}" for a,b in sorted(retained)])
            with self.subTest(retained=sorted(retained)):
                result = self.run_plan(text, "--anchor-id", "0")
                self.assert_geometry(result)
                self.assertEqual(result["Plan JSON:"]["ap"], 313*len(missing)+1250*max_fields)

    def test_two_portals_and_opposite_spokes_keep_all_portals(self):
        for candidates, ap in (([portal("b", .01, 0)], 313),
                               ([portal("b", .01, 0), portal("c", -.01, 0)], 626)):
            result = self.run_plan(document(portal("a", 0, 0), candidates))
            self.assert_geometry(result, "a", 0)
            self.assertEqual(result["Plan JSON:"]["ap"], ap)
            self.assertTrue(result["Plan JSON:"]["optimal"])

    def test_long_optional_link_under_retained_field_does_not_break_star(self):
        rows = [maxfield_row("A", 0, 0), maxfield_row("B", .3, 0),
                maxfield_row("C", 0, .3), maxfield_row("D", .10, .03),
                maxfield_row("E", .03, .10)]
        rows += [f"EXISTING_LINK; {a}; {b}" for a,b in ((0,1),(0,2),(1,2))]
        result = self.run_plan("\n".join(rows), "--anchor-id", "0")
        self.assert_geometry(result)
        plan = result["Plan JSON:"]
        self.assertGreater(plan["ap"], 626)
        self.assertFalse(plan["optimal"])
        self.assertEqual(plan["optimizationStatus"], "best_found")
        self.assertGreater(plan["apGap"], 0)
        spokes = {(s["from"], s["to"]) for s in plan["steps"]}
        self.assertTrue(all(("maxfield-portal-0", f"maxfield-portal-{p}") in spokes for p in (3,4)))

    def test_mandatory_link_with_both_endpoints_under_field_checks_distance(self):
        for distance, success in ((.001, True), (.03, False)):
            rows = [maxfield_row("A", 0, 0), maxfield_row("North", .3, 0),
                    maxfield_row("SE", -.15, .26), maxfield_row("SW", -.15, -.26),
                    maxfield_row("Inner", distance, distance)]
            rows += [f"EXISTING_LINK; {a}; {b}" for a,b in ((1,2),(2,3),(3,1))]
            result = self.run_plan("\n".join(rows), "--anchor-id", "0", success=success)
            if success:
                self.assert_geometry(result)
            else:
                self.assertIn("No executable all-Portal anchor plan found", result)

    def test_invalid_coordinates_and_missing_anchor(self):
        data = document(portal("a", 0, 0), [portal("b", 1, 0), portal("c", 0, 1)])
        for coords in ["91,0", "0,181", "NaN,0", "1,2 junk", "1;2"]:
            with self.subTest(coords=coords):
                data["portals"]["idOthers"]["bkmrk"]["0"]["latlng"] = coords
                self.assertIn("Invalid latlng", self.run_plan(data, success=False))
        data["portals"]["idOthers"]["bkmrk"]["0"]["latlng"] = "1,0"
        self.assertIn("not found", self.run_plan(data, "--anchor", "missing", success=False))
        del data["portals"]["idA"]
        self.assertIn("--anchor", self.run_plan(data, success=False))

    def test_degenerate_and_far_points(self):
        for candidates in [[], [portal("b", 1, 0), portal("c", 2, 0)],
                           [portal("b", 1, 0), portal("c", 0, 100)]]:
            with self.subTest(candidates=candidates):
                self.run_plan(document(portal("a", 0, 0), candidates), success=False)

    def test_invalid_json_and_cli(self):
        path = self.cwd / "portal.txt"
        for content in ["{", '{"portals": {}} trailing', '{"portals": {}, "portals": {}}']:
            path.write_text(content, encoding="utf-8")
            process = subprocess.run([BINARY, "--input", "portal.txt"], cwd=self.cwd, capture_output=True, timeout=10)
            self.assertNotEqual(process.returncode, 0)
            self.assertIn(b"Invalid bookmarks JSON", process.stderr)
        for options in [["--anchor"], ["--unknown"], ["--input", "missing.json"], ["--output", "--anchor", "a"]]:
            process = subprocess.run([BINARY, *options], cwd=self.cwd, capture_output=True, timeout=10)
            self.assertNotEqual(process.returncode, 0)
        self.assertEqual(subprocess.run([BINARY, "--help"], cwd=self.cwd, capture_output=True, timeout=10).returncode, 0)

    def test_maxfield_bom_comments_keys_sbul_and_numbers(self):
        text = "\ufeff# UTF-8 export\r\n\r\n" + "\r\n".join([
            maxfield_row("[固定锚点]", 0, 0, 1, True),
            "# Comments do not allocate IDs",
            maxfield_row("北", 1, 0, 1) + " # inline comment",
            maxfield_row("东", 0, 1),
        ])
        result = self.run_plan(text, "--anchor-id", "0")
        self.assert_overlay_files(result)
        plan = result["Plan JSON:"]
        self.assertEqual(plan["inputFormat"], "maxfield")
        self.assertIsNone(plan["anchorGuid"])
        self.assertFalse(plan["bookmarksAvailable"])
        self.assertEqual(plan["linkCount"], 3)
        self.assertEqual(plan["newFieldCount"], 1)
        self.assertEqual(plan["portals"][0]["latlng"], "0,0")
        self.assertTrue(plan["portals"][0]["sbul"])
        self.assertEqual(plan["portals"][0]["keysToFarm"], 1)
        self.assertTrue(all(p["guid"] is None for p in plan["portals"]))
        self.assertTrue(all(not f["bkmrk"] for f in result["Bookmarks JSON:"]["portals"].values()))
        # A valid exported Portal name may begin with a JSON delimiter.
        self.assert_overlay_files(self.run_plan(text.replace("\ufeff# UTF-8 export\r\n\r\n", ""), "--anchor-id", "2"))

    def test_maxfield_existing_links_do_not_repeat_or_consume_keys(self):
        text = "\n".join([maxfield_row("Anchor", 0, 0, 1), maxfield_row("North", 1, 0, 1),
                           maxfield_row("East", 0, 1, 0), "EXISTING_LINK; 0; 1"])
        result = self.run_plan(text, "--anchor-id", "0")
        self.assert_overlay_files(result)
        plan = result["Plan JSON:"]
        self.assertEqual(plan["existingLinks"], [{"from": "maxfield-portal-0", "to": "maxfield-portal-1", "fromNumber": 0, "toNumber": 1}])
        self.assertEqual(plan["linkCount"], 2)
        self.assertEqual(plan["keyRequirements"]["maxfield-portal-0"], 1)
        self.assertEqual(len(result["DrawTools JSON:"]), 3)
        self.assertEqual(result["DrawTools JSON:"][0]["color"], "#FF9900")
        self.assertEqual(sum(s["fieldCount"] for s in plan["steps"]), 1)
        # If the rim already exists, the last spoke closes the triangle.
        result = self.run_plan(text.replace("EXISTING_LINK; 0; 1", "EXISTING_LINK; 1; 2"), "--anchor-id", "0")
        self.assert_overlay_files(result)
        self.assertTrue(result["Plan JSON:"]["steps"][-1]["closesField"])
        self.assertEqual(result["Plan JSON:"]["steps"][-1]["to"], "maxfield-portal-0")

    def test_maxfield_existing_ring_and_crossing_mandatory_spoke(self):
        text = "\n".join([maxfield_row("Anchor", 0, 0), maxfield_row("North", 1, 0),
                           maxfield_row("East", 0, 1), maxfield_row("South", -1, 0), maxfield_row("West", 0, -1)])
        result = self.run_plan(text + "\nEXISTING_LINK; 1; 4", "--anchor-id", "0")
        self.assert_geometry(result, count=4)
        self.assert_overlay_files(result)
        self.assertEqual(result["Plan JSON:"]["linkCount"], 7)
        self.assertIn("mandatory anchor link", self.run_plan(text + "\nEXISTING_LINK; 1; 3", "--anchor-id", "0", success=False))
        ring = "\n".join(f"EXISTING_LINK; {a}; {b}" for a, b in [(1, 2), (2, 3), (3, 4), (4, 1)])
        result = self.run_plan(text + "\n" + ring, "--anchor-id", "0")
        self.assert_geometry(result, count=4)
        self.assertEqual(result["Plan JSON:"]["linkCount"], 4)
        self.assertTrue(result["Plan JSON:"]["optimal"])

    def test_maxfield_invalid_rows_and_directives(self):
        valid = "\n".join([maxfield_row("Anchor", 0, 0), maxfield_row("North", 1, 0), maxfield_row("East", 0, 1)])
        for bad in ["Bad; https://intel.ingress.com/intel?ll=1,2", maxfield_row("Bad", 91, 0),
                    maxfield_row("Bad", 1, 1, -1), maxfield_row("Bad", 1, 1) + "; 1; 2",
                    maxfield_row("Bad", 1, 1) + "; SBUL; SBUL", "Bad; https://example.com/?pll=1,2",
                    "EXISTING_LINK; 0; 9", "EXISTING_LINK; 0; 0", "EXISTING_LINK; 0",
                    "EXISTING_LINK; x; 1", "EXISTING_LINK; 0; 1\nEXISTING_LINK; 1; 0",
                    maxfield_row("Duplicate", 1, 0)]:
            with self.subTest(row=bad):
                self.assertIn("Line", self.run_plan(valid + "\n" + bad, "--anchor-id", "0", success=False))
        self.assertIn("--anchor-id", self.run_plan(valid, success=False))
        for options in [("--anchor-id", "3"), ("--anchor-id", "-1"), ("--anchor-id", "1.5"),
                        ("--anchor-id", "0", "--anchor", "a")]:
            self.run_plan(valid, *options, success=False)
        self.assertIn("no new Overlay", self.run_plan(valid + "\nEXISTING_LINK; 0; 1\nEXISTING_LINK; 0; 2\nEXISTING_LINK; 1; 2", "--anchor-id", "0", success=False))

    def test_maxfield_default_filename_listing_and_percent_encoded_pll(self):
        text = "\n".join([maxfield_row("Anchor", 0, 0), maxfield_row("North", 1, 0), maxfield_row("East", 0, 1)])
        path = self.cwd / "maxfield-portals.txt"
        path.write_text(text.replace("pll=1,0", "pll=1%2C0"), encoding="utf-8-sig")
        process = subprocess.run([BINARY, "--list-portals"], cwd=self.cwd, capture_output=True, encoding="utf-8", timeout=10)
        self.assertEqual(process.returncode, 0, process.stderr)
        self.assertIn("0\tAnchor\t0,0", process.stdout)
        self.assertIn("2\tEast\t0,1", process.stdout)
        self.assertFalse((self.cwd / "fan-result.txt").exists())
        process = subprocess.run([BINARY, "--anchor-id", "0"], cwd=self.cwd, capture_output=True, timeout=10)
        self.assertEqual(process.returncode, 0, process.stderr)
        self.assertTrue((self.cwd / "agent_assignments.csv").exists())

    def test_maxfield_sbul_capacity_with_retained_outgoing_links(self):
        rows = [maxfield_row("Anchor", 0, 0)] + [maxfield_row(f"p{i}", *destination(0, 0, i * 40, .1)) for i in range(9)]
        links = [f"EXISTING_LINK; 0; {i}" for i in range(1, 10)]
        self.assertIn("capacity", self.run_plan("\n".join(rows + links), "--anchor-id", "0", success=False))
        rows[0] += "; SBUL"
        result = self.run_plan("\n".join(rows + links), "--anchor-id", "0")
        self.assert_overlay_files(result)
        self.assertEqual(result["Plan JSON:"]["linkCount"], 9)
        self.assert_geometry(result)


if __name__ == "__main__":
    unittest.main()
