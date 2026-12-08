"""Verify exports using Maxfield-Link-Overlay's actual Java parser and key counter.

Requires an Overlay source checkout, a JDK, and its org.json dependency JAR.
Only temporary files are written; the Overlay checkout is never modified.
"""

import argparse
import json
import math
import os
from pathlib import Path
import re
import subprocess
import tempfile


def execute(arguments, **kwargs):
    return subprocess.run(arguments, check=True, capture_output=True, encoding="utf-8", timeout=60, **kwargs).stdout


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binary", type=Path)
    parser.add_argument("--overlay-repo", type=Path, required=True)
    parser.add_argument("--json-jar", type=Path, required=True)
    parser.add_argument("--javac", default="javac")
    parser.add_argument("--java", default="java")
    parser.add_argument("--all-modules",action="store_true",help="Also run every common public module command beside the FanField binary.")
    options = parser.parse_args()
    source = options.overlay_repo / "app/src/main/java/io/github/xclear0/maxfieldoverlay"
    with tempfile.TemporaryDirectory() as temporary:
        root = Path(temporary)
        classes = root / "classes"
        classes.mkdir()
        # Android generates R.java; the parser only uses these integer error
        # resource IDs. The parsing and key-counting classes stay unmodified.
        resources = sorted(set(re.findall(r"R\.string\.(\w+)", (source / "PlanParser.java").read_text(encoding="utf-8"))))
        resource_stub = root / "R.java"
        resource_stub.write_text("package io.github.xclear0.maxfieldoverlay;\n"
                                 "final class R { static final class string {\n" +
                                 "\n".join(f"static final int {name} = {index};" for index, name in enumerate(resources)) +
                                 "\n}}\n", encoding="utf-8")
        harness = Path(__file__).with_name("OverlayCompatibility.java")
        execute([options.javac, "-encoding", "UTF-8", "-cp", str(options.json_jar.resolve()),
                 "-d", str(classes), str(resource_stub), str(harness),
                 *(str(source / name) for name in ("PlanParser.java", "LinkStep.java", "PlanKeys.java"))])
        sample = Path(__file__).resolve().parents[1] / "src/FanField/fan-portal-sample.txt"
        cases = [json.loads(sample.read_text(encoding="utf-8"))]
        special = json.loads(sample.read_text(encoding="utf-8"))
        special["portals"]["idA"]["bkmrk"]["anchor"]["label"] = ' 同名, "中文" ; '
        labels = ['同名, "中文" ;', '行一\r\n行二\t尾\u0085段\u2028末\u2029', "", "Another, Portal"]
        for entry, label in zip(special["portals"]["idOthers"]["bkmrk"].values(), labels):
            entry["label"] = label
        cases.append(special)
        # Highest supported portal count still fits Overlay's 10,000-Link cap.
        cases.append({"portals": {
            "idA": {"bkmrk": {"a": {"guid": "anchor", "label": "Anchor", "latlng": "0,0"}}},
            "idOthers": {"bkmrk": {
                str(i): {"guid": f"p{i}", "label": f"Portal {i}",
                         "latlng": f"{math.cos(i * 2 * math.pi / 999):.12f},{math.sin(i * 2 * math.pi / 999):.12f}"}
                for i in range(999)}}}})
        for filename in ("maxfield-portals-sample.txt", "maxfield-retained-sample.txt", "maxfield-ap-sample.txt"):
            cases.append((sample.parent / filename).read_text(encoding="utf-8"))
        if options.all_modules:
            xy=[(0.,0.),(.01,0.),(0.,.01),(1/300,1/300),(4/900,1/900),(4/900,4/900),(1/900,4/900)]
            text="\n".join(f'Portal {i}; https://intel.ingress.com/intel?pll={lat:.12f},{lng:.12f}; 3' for i,(lat,lng) in enumerate(xy))
            suffix=".exe" if os.name=="nt" else ""
            for name,flags in (("baf-choose",["--group-a","0","--group-b","1"]),("choose",[]),("morekey",["--more-keys","0"]),
                               ("mult-choose",["--group-a","0","--group-b","1"]),("tri-choose",[]),("reswue",[]),("act",[])):
                cases.append((options.binary.resolve().parent/(name+suffix),text,flags))
        for index, data in enumerate(cases):
            directory = root / f"case-{index}"
            directory.mkdir()
            input_path, report = directory / "portal.txt", directory / "fan-result.txt"
            module_case=isinstance(data,tuple)
            binary,extra=options.binary.resolve(),[]
            if module_case:
                binary,data,extra=data
            input_path.write_text(data if isinstance(data, str) else json.dumps(data, ensure_ascii=False), encoding="utf-8-sig")
            arguments = [str(binary), "--input", str(input_path), "--output", str(report),*extra]
            if isinstance(data, str) and not module_case:
                arguments += ["--anchor-id", "0"]
            execute(arguments)
            plan = json.loads(report.read_text(encoding="utf-8").split("Plan JSON:\n", 1)[1])
            portals = {p["ref"]: p for p in plan["portals"]}
            expected = [{"linkNumber": step["step"], "agentNumber": 1,
                         "originNumber": portals[step["from"]]["number"], "originName": portals[step["from"]]["name"],
                         "destinationNumber": portals[step["to"]]["number"], "destinationName": portals[step["to"]]["name"]}
                        for step in plan["steps"]]
            paths = [directory / name for name in ("agent_assignments.txt", "agent_1_assignment.txt", "agent_assignments.csv")]
            parsed = json.loads(execute([options.java, "-Dfile.encoding=UTF-8", "-cp",
                                        os.pathsep.join((str(classes), str(options.json_jar.resolve()))),
                                        "io.github.xclear0.maxfieldoverlay.OverlayCompatibility", *map(str, paths)]))
            for file in parsed:
                if file["steps"] != expected:
                    raise AssertionError(f"Parser mismatch: {file['path']}")
                if file["totalKeys"] != len(expected):
                    raise AssertionError(f"Key count mismatch: {file['path']}")
                remaining = [sum(future["destinationNumber"] == step["originNumber"] for future in expected[i + 1:])
                             for i, step in enumerate(expected)]
                if file["remainingKeys"] != remaining:
                    raise AssertionError(f"Future key count mismatch: {file['path']}")
            print(f"Case {index + 1}: all 3 formats accepted; {len(expected)} Links; names, IDs, order and key counts match.")
        print("Overlay compatibility verified against its actual Java source.")


if __name__ == "__main__":
    main()
