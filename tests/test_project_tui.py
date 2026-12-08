"""Run every real project tool through the unified TUI's job adapter."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unicodedata
import unittest
from plan_checks import read_plan, validate_plan

TUI = str(Path(sys.argv.pop(1)).resolve())
ACTIONS = str(Path(sys.argv.pop(1)).resolve()) if len(sys.argv)>1 else None
ROOT = Path(__file__).resolve().parents[1]


def labeled_hcf():
    points = {"A1": (0., 0.), "A2": (.01, 0.), "A3": (0., .01)}
    for label, parents in (("B1", ("A1", "A2", "A3")), ("C1", ("A1", "A2", "B1")),
                           ("C2", ("A2", "A3", "B1")), ("C3", ("A3", "A1", "B1"))):
        points[label] = tuple(sum(points[p][axis] for p in parents)/3 for axis in (0, 1))
    data = {"portals": {}}
    for label, (lat, lng) in points.items():
        data["portals"].setdefault(label[0], {"bkmrk": {}})["bkmrk"][label] = {
            "guid": "portal-"+label, "label": "中文 "+label, "latlng": f"{lat:.12f},{lng:.12f}"}
    return data, points


class ProjectTuiTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.cwd = Path(self.temporary.name)/"中文 路径 & literal"
        self.cwd.mkdir()
        self.output = self.cwd/"result root"
        self.input = self.cwd/"bookmarks.json"
        self.data, self.points = labeled_hcf()
        self.input.write_text(json.dumps(self.data, ensure_ascii=False, indent=2), encoding="utf-8-sig")

    def execute(self, *arguments, success=True):
        result = subprocess.run([TUI, *map(str, arguments)], cwd=self.cwd, capture_output=True,
                                encoding="utf-8", errors="replace", timeout=30)
        if success:
            self.assertEqual(result.returncode, 0, result.stderr+result.stdout)
        else:
            self.assertNotEqual(result.returncode, 0, result.stdout)
        return result

    def run_module(self, module, *arguments, source=None):
        self.execute("--module", module, "--input", source or self.input, "--output-dir", self.output,
                     *arguments, "--run")
        jobs = sorted(self.output.glob(module+"-*"))
        self.assertTrue(jobs)
        job = jobs[-1]
        self.assertTrue((job/"request.json").is_file())
        return job

    def frame(self, *arguments, width=120, height=32):
        path = self.cwd/"frame.txt"
        self.execute(*arguments, "--output-dir", self.output, "--snapshot", path,
                     "--width", width, "--height", height)
        text = path.read_text(encoding="utf-8")
        self.assertNotIn("\x1b", text)
        self.assertEqual(len(text.splitlines()), height)
        for line in text.splitlines():
            self.assertEqual(sum(0 if unicodedata.combining(c) else 2 if unicodedata.east_asian_width(c) in ("W","F") else 1 for c in line), width)
        self.assertFalse(self.output.exists(), "Rendering a module must not execute it or create output directories.")
        return text

    def test_startup_menu_contains_all_eight_modules(self):
        text = self.frame()
        for name in ("FanField", "BAF", "HCF / homogeneous", "MoreKeys", "MultField", "TriField", "RESWUE", "single-agent"):
            self.assertIn(name, text)
        self.frame(width=80, height=24)

    def test_all_module_configurations_render_without_execution(self):
        for module in ("baf","hcf","morekeys","mult","tri","reswue","single"):
            with self.subTest(module=module):
                text = self.frame("--module", module, "--input", self.input)
                self.assertIn("PORTALS 7 / 7", text)
                self.assertIn("中文", text)
                self.assertIn("F5/R Run", text)

    def test_geometry_tools_run_on_exporter_input_and_do_not_publish_fake_guids(self):
        source = self.cwd/"exporter.txt"
        source.write_text("\n".join(f"{key}; https://intel.ingress.com/intel?pll={lat:.12f},{lng:.12f}; 3"
                                    for key,(lat,lng) in self.points.items()), encoding="utf-8-sig")
        for module, options, report in (("baf",("--group-a",0,"--group-b",1),"fan-result.txt"),
                ("hcf",(),"fan-result.txt"),("morekeys",("--more-keys",0),"fan-result.txt"),
                ("mult",("--group-a",0,"--group-b",1),"fan-result.txt"),("tri",(),"fan-result.txt"),("reswue",(),"fan-result.txt"),("single",(),"fan-result.txt")):
            with self.subTest(module=module):
                job = self.run_module(module,*options,source=source)
                content = (job/report).read_text(encoding="utf-8")
                self.assertIn("DrawTools JSON:",content)
                validate_plan(self,read_plan(job/report),job)
                self.assertNotIn('"guid":"maxfield-portal-',content)
                self.assertTrue(list(job.glob("*.drawtools.json")))
                self.assertFalse(list(job.glob("*.bookmarks.json")))
                self.assertNotIn("not found", (job/"log.txt").read_text(encoding="utf-8"))

    def test_hcf_bookmarks_feed_reswue_and_real_guids_are_preserved(self):
        job = self.run_module("hcf")
        bookmarks = sorted(job.glob("*.bookmarks.json"))
        self.assertTrue(bookmarks)
        converted = self.run_module("reswue",source=bookmarks[0])
        payload = json.loads((converted/"reswue.json").read_text(encoding="utf-8"))
        expected = {"portal-"+key for key in self.points}
        self.assertEqual({p["guid"] for p in payload["Portals"]},expected)
        self.assertTrue(payload["Links"])
        # The whole multi-solution HCF report can also be selected directly.
        self.assertTrue((self.run_module("reswue",source=job/"fan-result.txt")/"reswue.json").exists())

    def test_single_agent_action_table_uses_selected_route(self):
        order = ("C1","C2","C3","B1","A1","A2","A3")
        route = self.cwd/"route.json"
        route.write_text(json.dumps([{"type":"polyline","latLngs":[{"lat":self.points[k][0],"lng":self.points[k][1]} for k in order]}]),encoding="utf-8")
        job = self.run_module("single","--route",route)
        content = (job/"act.txt").read_text(encoding="utf-8")
        self.assertIn("Keys to farm\tOutLinks",content)
        validate_plan(self,read_plan(job/"fan-result.txt"),job)
        self.assertNotIn("出现问题",content)
        self.assertIn("中文 C1",content)
        original = route.read_text(encoding="utf-8")
        route.write_text(json.dumps([{"type":"polyline","latLngs":[{"lat":0,"lng":0}]*7}]),encoding="utf-8")
        result = self.execute("--module","single","--input",self.input,"--route",route,"--run",success=False)
        self.assertIn("repeated Portal",result.stderr)
        route.write_text(original,encoding="utf-8")

    def test_invalid_settings_fail_before_any_job_is_created(self):
        for module, options, message in (("baf",(),"base endpoint"),("mult",(),"group A"),
                ("morekeys",(),"MoreKeys"),("hcf",("--layers",7),"367 Portals"),
                ("single",("--start-id",99),"start ID")):
            with self.subTest(module=module):
                result = self.execute("--module",module,"--input",self.input,"--output-dir",self.output,*options,"--run",success=False)
                self.assertIn(message,result.stderr)
                self.assertFalse(self.output.exists())
        result = self.execute("--module","baf","--input",self.input,"--snapshot",self.cwd/"no.txt","--run",success=False)
        self.assertIn("never runs a task",result.stderr)

    def test_each_run_keeps_previous_results(self):
        first = self.run_module("baf","--group-a",0,"--group-b",1)
        content = (first/"fan-result.txt").read_bytes()
        second = self.run_module("baf","--group-a",0,"--group-b",1)
        self.assertNotEqual(first,second)
        self.assertEqual((first/"fan-result.txt").read_bytes(),content)

    def test_all_public_commands_use_the_common_input_output_and_start(self):
        tools=(("baf-choose","BAF",("--group-a",0,"--group-b",1)),("choose","HCF",()),
               ("morekey","HCF-MoreKeys",("--more-keys",0)),("mult-choose","MultField",("--group-a",0,"--group-b",1)),
               ("tri-choose","TriField",()),("reswue","HCF-RESWUEV1",()),("act","HCF-SingleWork",()))
        suffix=".exe" if os.name=="nt" else ""
        binary=Path(TUI).parent
        for name,folder,flags in tools:
            candidates=(binary/(name+suffix),binary/folder/(name+suffix),binary.parent/folder/(name+suffix))
            executable=next(p for p in candidates if p.is_file())
            root=self.cwd/name
            root.mkdir()
            report=root/"fan-result.txt"
            with self.subTest(tool=name):
                result=subprocess.run([str(executable),"--input",str(self.input),"--output",str(report),"--start-id","0",*map(str,flags)],
                                      cwd=self.cwd,capture_output=True,encoding="utf-8",errors="replace",timeout=30)
                self.assertEqual(result.returncode,0,result.stdout+result.stderr)
                validate_plan(self,read_plan(report),root)

    def test_common_plan_roundtrip_keeps_keys_and_retained_links(self):
        source=self.cwd/"exporter.txt"
        source.write_text("\n".join(f"{label}; https://intel.ingress.com/intel?pll={lat:.12f},{lng:.12f}; 8"+("; SBUL" if label=="A1" else "")
                         for label,(lat,lng) in self.points.items())+"\nEXISTING_LINK; 0; 1\n",encoding="utf-8")
        first=self.run_module("hcf","--start-id",0,source=source)
        original=read_plan(first/"fan-result.txt")
        validate_plan(self,original,first)
        second=self.run_module("single","--start-id",2,source=first/"fan-result.txt")
        revised=read_plan(second/"fan-result.txt")
        validate_plan(self,revised,second)
        self.assertEqual(revised["existingLinks"],original["existingLinks"])
        self.assertEqual(revised["ap"],original["ap"])
        self.assertTrue(revised["sourceExecutionReused"])
        self.assertEqual({tuple(sorted(t)) for t in revised["fields"]},{tuple(sorted(t)) for t in original["fields"]})
        same_start=self.run_module("single","--start-id",0,source=first/"fan-result.txt")
        improved=read_plan(same_start/"fan-result.txt")
        self.assertLessEqual(improved["walkingRoute"]["distanceKm"],original["walkingRoute"]["distanceKm"]+1e-7)
        self.assertEqual([(p["inputId"],p["ref"],p["keysAvailable"],p["sbul"]) for p in revised["portals"]],
                         [(p["inputId"],p["ref"],p["keysAvailable"],p["sbul"]) for p in original["portals"]])
        converted=self.run_module("reswue",source=first/"fan-result.txt")
        validate_plan(self,read_plan(converted/"fan-result.txt"),converted)
        payload=json.loads((converted/"reswue.json").read_text(encoding="utf-8"))
        self.assertFalse(payload["available"])
        self.assertTrue(all(p["guid"] is None for p in payload["Portals"]))

    def test_fan_uses_the_same_headless_entry_and_fixed_walking_start(self):
        source=ROOT/"src/FanField/maxfield-ap-sample.txt"
        self.execute("--module","fan","--input",source,"--anchor-id",0,"--start-id",1,"--output-dir",self.output,"--run")
        plan=read_plan(self.output/"fan-result.txt")
        validate_plan(self,plan,self.output)
        self.assertEqual(plan["module"],"fan")
        self.assertEqual(plan["ap"],6878)
        self.assertEqual(plan["walkingRoute"]["startInputId"],1)

    def test_overlay_portal_numbers_survive_fan_to_single_roundtrip(self):
        points=((0,0),(.009,0),(0,.009),(.002,.002))
        source=self.cwd/"four.json"
        source.write_text(json.dumps({"portals":{"idOthers":{"bkmrk":{str(i):{"guid":f"p{i}","label":f"p{i}","latlng":f"{lat},{lng}"} for i,(lat,lng) in enumerate(points)}}}}),encoding="utf-8")
        self.execute("--module","fan","--input",source,"--anchor-id",2,"--start-id",1,"--output-dir",self.output,"--run")
        original=read_plan(self.output/"fan-result.txt")
        job=self.run_module("single","--start-id",1,source=self.output/"fan-result.txt")
        revised=read_plan(job/"fan-result.txt")
        validate_plan(self,revised,job)
        self.assertEqual({p["ref"]:p["number"] for p in original["portals"]},{p["ref"]:p["number"] for p in revised["portals"]})

    def test_crossing_retained_link_is_rejected_by_common_execution(self):
        source=self.cwd/"blocked.txt"
        source.write_text("\n".join(f"p{i}; https://intel.ingress.com/intel?pll={lat},{lng}"
                          for i,(lat,lng) in enumerate(((0,0),(0,.02),(.01,.01),(-.01,.01))))+"\nEXISTING_LINK; 2; 3",encoding="utf-8")
        self.execute("--module","baf","--input",source,"--group-a",0,"--group-b",1,"--output-dir",self.output,"--run",success=False)
        self.assertFalse(list(self.output.glob("*/agent_assignments.csv")))
        logs="\n".join(p.read_text(encoding="utf-8") for p in self.output.glob("*/planner-log.txt"))
        self.assertIn("cross",logs)

    @unittest.skipUnless(ACTIONS,"Provide the native action test binary.")
    def test_keyboard_workflow_runs_and_cancels_real_tasks(self):
        result = subprocess.run([ACTIONS,str(ROOT/"src/FanField/maxfield-portals-sample.txt"),str(self.cwd)],
                                capture_output=True,encoding="utf-8",errors="replace",timeout=30)
        self.assertEqual(result.returncode,0,result.stderr)
        self.assertIn("Project TUI action tests passed",result.stdout)

    @unittest.skipIf(os.name=="nt","Native Win32 keyboard dispatch is covered by the action binary.")
    def test_posix_terminal_menu_job_and_restoration(self):
        import fcntl
        import pty
        import select
        import struct
        import termios
        import time
        master,slave=pty.openpty()
        original=termios.tcgetattr(slave)
        fcntl.ioctl(slave,termios.TIOCSWINSZ,struct.pack("HHHH",32,120,0,0))
        process=subprocess.Popen([TUI,"--module","baf","--input",str(self.input),"--output-dir",str(self.output)],
                                 stdin=slave,stdout=slave,stderr=slave,cwd=self.cwd)
        received=bytearray()
        def wait_for(text):
            deadline=time.monotonic()+10
            while text not in received and time.monotonic()<deadline:
                if select.select([master],[],[],.2)[0]: received.extend(os.read(master,65536))
            self.assertIn(text,received[-200000:])
            received.clear()
        try:
            wait_for(b"BAF / nested")
            os.write(master,b"1\x1b[B2r")
            wait_for(b"DONE:")
            os.write(master,b"\r")
            wait_for(b"RESULT VIEWER")
            os.write(master,b"\x1b")
            time.sleep(.1)
            os.write(master,b"\x1bOS")
            wait_for(b"PROJECT MODULES")
            os.write(master,b"q")
            process.wait(timeout=5)
            self.assertEqual(process.returncode,0)
            self.assertEqual(termios.tcgetattr(slave),original)
        finally:
            if process.poll() is None: process.kill(); process.wait()
            os.close(master); os.close(slave)


if __name__ == "__main__":
    unittest.main()
