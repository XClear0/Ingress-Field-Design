"""End-to-end tests; all generated inputs/outputs stay in a temporary directory."""

import csv
import json
import math
from pathlib import Path
import random
import re
import subprocess
import sys
import tempfile
import unittest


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

    def assert_geometry(self, result, anchor_guid, count):
        plan = result["Plan JSON:"]
        self.assertEqual(plan["anchorGuid"], anchor_guid)
        self.assertEqual(plan["fieldCount"], count)
        self.assertEqual(plan["linkCount"], 2 * count + 1)
        self.assertEqual(plan["selectedPortalCount"], count + 2)
        order = plan["portalOrder"]
        self.assertEqual(len(order), len(set(order)))
        self.assertNotIn(anchor_guid, order)
        selected = {}
        for folder in result["Bookmarks JSON:"]["portals"].values():
            for entry in folder["bkmrk"].values():
                selected[entry["guid"]] = tuple(map(float, entry["latlng"].split(",")))
        self.assertEqual(set(selected), {anchor_guid, *order})
        self.assertEqual(plan["fields"], [[anchor_guid, a, b] for a, b in zip(order, order[1:])])
        expected_steps = []
        for i, guid in enumerate(order):
            expected_steps.append((guid, anchor_guid, False))
            if i:
                expected_steps.append((guid, order[i - 1], True))
        self.assertEqual([(s["from"], s["to"], s["closesField"]) for s in plan["steps"]], expected_steps)
        expected_keys = {anchor_guid: len(order), **{guid: 1 for guid in order[:-1]}}
        self.assertEqual(plan["keyRequirements"], expected_keys)
        lines = result["DrawTools JSON:"]
        self.assertEqual(len(lines), len(expected_steps))
        for line, (a, b, _) in zip(lines, expected_steps):
            self.assertEqual(line["type"], "polyline")
            self.assertEqual([(p["lat"], p["lng"]) for p in line["latLngs"]], [selected[a], selected[b]])
        # Independently project the sphere and check every pair of disjoint
        # edges, as well as links passing through another selected portal.
        lat0, lng0 = map(math.radians, selected[anchor_guid])
        projected = {anchor_guid: (0.0, 0.0)}
        for guid, position in selected.items():
            if guid == anchor_guid:
                continue
            lat, lng = map(math.radians, position)
            delta = lng - lng0
            denom = math.sin(lat0) * math.sin(lat) + math.cos(lat0) * math.cos(lat) * math.cos(delta)
            projected[guid] = (math.cos(lat) * math.sin(delta) / denom,
                               (math.cos(lat0) * math.sin(lat) - math.sin(lat0) * math.cos(lat) * math.cos(delta)) / denom)

        def orient(a, b, c):
            ax, ay = projected[a]
            bx, by = projected[b]
            cx, cy = projected[c]
            return (bx - ax) * (cy - ay) - (by - ay) * (cx - ax)

        edges = [(a, b) for a, b, _ in expected_steps]
        for i, (a, b) in enumerate(edges):
            for c, d in edges[i + 1:]:
                if len({a, b, c, d}) == 4:
                    crossed = orient(a, b, c) * orient(a, b, d) < 0 and orient(c, d, a) * orient(c, d, b) < 0
                    self.assertFalse(crossed, (a, b, c, d))
            for c in selected:
                if c in (a, b):
                    continue
                if abs(orient(a, b, c)) < 1e-16:
                    ax, ay = projected[a]
                    bx, by = projected[b]
                    cx, cy = projected[c]
                    self.assertGreaterEqual((cx - ax) * (cx - bx) + (cy - ay) * (cy - by), -1e-16)

    def test_sample_and_custom_paths(self):
        sample = json.loads((ROOT / "src/FanField/fan-portal-sample.txt").read_text(encoding="utf-8"))
        result = self.run_plan(sample, "--input", "portal.txt", "--output", "fan-result.txt")
        self.assert_geometry(result, "sample-anchor", 3)
        self.assert_overlay_files(result)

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
            "report.txt", "agent_assignments.txt", "agent_1_assignment.txt", "agent_assignments.csv"})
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

    def test_same_ray_and_coincident_portals_are_excluded(self):
        data = document(portal("a", 0, 0), [portal("near", 1, 0), portal("far", 2, 0),
                        portal("east", 0, 1), portal("overlap", 0, 0)])
        result = self.run_plan(data)
        self.assert_geometry(result, "a", 1)
        self.assertEqual(result["Plan JSON:"]["skippedSameBearing"], 1)
        self.assertEqual(result["Plan JSON:"]["skippedCoincident"], 1)
        self.assertEqual(set(result["Plan JSON:"]["portalOrder"]), {"near", "east"})

    def test_duplicate_guids_across_folders(self):
        a, b, c = portal("a", 0, 0), portal("b", 1, 0), portal("c", 0, 1)
        data = document(a, [a, b, c])
        result = self.run_plan(data)
        self.assert_geometry(result, "a", 1)
        self.assertEqual(result["Plan JSON:"]["inputPortalCount"], 3)
        data["portals"]["idOthers"]["bkmrk"]["0"] = portal("a", 2, 2)
        self.assertIn("Conflicting", self.run_plan(data, success=False))

    def test_full_circle_has_an_open_cut(self):
        result = self.run_plan(document(portal("a", 0, 0), [portal("n", 1, 0), portal("e", 0, 1),
                                    portal("s", -1, 0), portal("w", 0, -1)]))
        self.assert_geometry(result, "a", 3)
        self.assertAlmostEqual(result["Plan JSON:"]["spanDegrees"], 270)

    def test_random_layouts_dateline_and_poles(self):
        rng = random.Random(20261202)
        for lat, lng in [(0, 179.99), (89.9, 0), (-89.9, 179.9), (45, -120), (0, 0)]:
            with self.subTest(anchor=(lat, lng)):
                candidates = [portal(f"p{i:02}", *destination(lat, lng, rng.uniform(0, 360), rng.uniform(.01, 3))) for i in range(32)]
                data = document(portal("a", lat, lng), candidates)
                result = self.run_plan(data)
                self.assert_geometry(result, "a", 31)
                shuffled = candidates[:]
                rng.shuffle(shuffled)
                self.assertEqual(result, self.run_plan(document(portal("a", lat, lng), shuffled)))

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
        for candidates in [[], [portal("b", 1, 0)], [portal("b", 1, 0), portal("c", 2, 0)],
                           [portal("b", 1, 0), portal("c", -1, 0)],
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

    def test_maxfield_existing_rim_constrains_the_cut(self):
        text = "\n".join([maxfield_row("Anchor", 0, 0), maxfield_row("North", 1, 0),
                           maxfield_row("East", 0, 1), maxfield_row("South", -1, 0), maxfield_row("West", 0, -1)])
        base = self.run_plan(text, "--anchor-id", "0")["Plan JSON:"]
        ids = {p["ref"]: p["inputId"] for p in base["portals"]}
        first, last = (ids[base["portalOrder"][i]] for i in (0, -1))
        result = self.run_plan(text + f"\nEXISTING_LINK; {first}; {last}", "--anchor-id", "0")
        self.assert_overlay_files(result)
        self.assertNotEqual(result["Plan JSON:"]["portalOrder"], base["portalOrder"])
        self.assertEqual(result["Plan JSON:"]["linkCount"], 6)
        self.assertIn("incompatible", self.run_plan(text + "\nEXISTING_LINK; 1; 3", "--anchor-id", "0", success=False))
        ring = "\n".join(f"EXISTING_LINK; {a}; {b}" for a, b in [(1, 2), (2, 3), (3, 4), (4, 1)])
        self.assertIn("closed ring", self.run_plan(text + "\n" + ring, "--anchor-id", "0", success=False))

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
        self.assertEqual(result["Plan JSON:"]["linkCount"], 8)


if __name__ == "__main__":
    unittest.main()
