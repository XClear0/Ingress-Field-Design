"""Test headless TUI frames and real action dispatch without a terminal emulator."""

import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time
import unicodedata
import unittest

TUI = str(Path(sys.argv.pop(1)).resolve())
CLI = str(Path(sys.argv.pop(1)).resolve())
ACTIONS = str(Path(sys.argv.pop(1)).resolve())
ROOT = Path(__file__).resolve().parents[1]
SAMPLE = ROOT / "src/FanField/maxfield-portals-sample.txt"


class TuiTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.cwd = Path(self.temporary.name)

    def execute(self, binary, *arguments):
        return subprocess.run([binary, *map(str, arguments)], cwd=self.cwd, capture_output=True,
                              encoding="utf-8", errors="replace", timeout=15)

    def frame(self, *options, source=SAMPLE, width=120, height=32):
        snapshot = self.cwd / "screen.txt"
        output = self.cwd / "not-created"
        result = self.execute(TUI, "--input", source, "--output-dir", output,
                              "--snapshot", snapshot, "--width", width, "--height", height, *options)
        self.assertEqual(result.returncode, 0, result.stderr)
        text = snapshot.read_text(encoding="utf-8")
        self.assertNotIn("\x1b", text)
        lines = text.splitlines()
        self.assertEqual(len(lines), height)
        for line in lines:
            cells = sum(0 if unicodedata.combining(ch) else 2 if unicodedata.east_asian_width(ch) in ("W", "F") else 1 for ch in line)
            self.assertEqual(cells, width, repr(line))
        self.assertFalse(output.exists(), "Preview must not write the plan or output directory.")
        return text

    def test_preview_and_all_three_views(self):
        text = self.frame("--anchor-id", 0)
        self.assertIn("Fields 3 new / 3 total", text)
        self.assertIn("Links  7 new / 0 retained", text)
        self.assertIn("Keys   7 needed / 4 to farm", text)
        self.assertIn("AP 5941 / 5941 OPTIMAL", text)
        self.assertIn("A0", text)
        self.assertIn("#1 -> #0 Anchor", self.frame("--anchor-id", 0, "--view", "links"))
        self.assertIn("#0  4 / 2 / 2", self.frame("--anchor-id", 0, "--view", "keys"))

    def test_load_does_not_auto_select_or_export(self):
        text = self.frame()
        self.assertIn("Anchor none", text)
        self.assertIn("Enter: anchor + preview", text)

    def test_maximum_ap_preview_matches_shared_core(self):
        source = ROOT / "src/FanField/maxfield-ap-sample.txt"
        text = self.frame("--anchor-id", 0, source=source)
        self.assertIn("Fields 4 new / 4 total", text)
        self.assertIn("Links  6 new / 0 retained", text)
        self.assertIn("AP 6878 / 6878 OPTIMAL", text)

    def test_filter_names_ids_and_no_matches(self):
        self.assertIn("PORTALS 1/5", self.frame("--query", "North east"))
        self.assertIn("PORTALS 1/5", self.frame("--query", "4"))
        self.assertIn("No matches.", self.frame("--query", "does-not-exist"))

    def test_unicode_names_paths_and_cli_shared_io(self):
        folder = self.cwd / "中文 路径"
        folder.mkdir()
        source = folder / "候选 Portal.txt"
        source.write_text(SAMPLE.read_text(encoding="utf-8").replace("Anchor;", "固定锚点;").replace("North west;", "西北雕塑;"), encoding="utf-8-sig")
        text = self.frame("--anchor-id", 0, source=source)
        self.assertIn("固定锚点", text)
        self.assertIn("西北雕塑", text)
        report = folder / "中文结果.txt"
        process = self.execute(CLI, "--input", source, "--anchor-id", 0, "--output", report)
        self.assertEqual(process.returncode, 0, process.stderr)
        plan = json.loads(report.read_text(encoding="utf-8").split("Plan JSON:\n", 1)[1])
        self.assertEqual(plan["linkCount"], 7)

    def test_retained_links_and_bookmarks_input(self):
        retained = ROOT / "src/FanField/maxfield-retained-sample.txt"
        self.assertIn("Links  4 new / 3 retained", self.frame("--anchor-id", 0, source=retained))
        self.assertIn("Fields 2 new / 3 total", self.frame("--anchor-id", 0, source=retained))
        bookmarks = ROOT / "src/FanField/fan-portal-sample.txt"
        self.assertIn("PORTALS 5/5", self.frame(source=bookmarks))

    def test_minimum_size_and_actionable_errors(self):
        self.assertIn("Resize terminal", self.frame(width=60, height=18))
        self.assertIn("ERROR:", self.frame("--anchor-id", 999))
        self.assertIn("Anchor ID is out of range", self.frame("--anchor-id", 999))
        self.assertIn("F6/G Export", self.frame("--anchor-id", 0, width=80, height=24))

    def test_help_invalid_options_and_redirected_terminal(self):
        self.assertEqual(self.execute(TUI, "--help").returncode, 0)
        for arguments in [("--unknown",), ("--input",), ("--width", 0), ("--view", "other"), ("--anchor-id", -1)]:
            self.assertNotEqual(self.execute(TUI, *arguments).returncode, 0)
        result = self.execute(TUI, "--input", SAMPLE)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("interactive terminal", result.stderr)

    def test_keyboard_workflow_safety_and_file_browser(self):
        result = self.execute(ACTIONS, SAMPLE, self.cwd)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("TUI action tests passed", result.stdout)

    @unittest.skipIf(os.name == "nt", "Windows console workflow is checked in a real ConPTY session.")
    def test_posix_terminal_keys_export_and_mode_restoration(self):
        import fcntl
        import pty
        import select
        import struct
        import termios

        master, slave = pty.openpty()
        original = termios.tcgetattr(slave)
        fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", 32, 120, 0, 0))
        output = self.cwd / "pty-output"
        process = subprocess.Popen([TUI, "--input", str(SAMPLE), "--output-dir", str(output)],
                                   cwd=self.cwd, stdin=slave, stdout=slave, stderr=slave, close_fds=True)
        received = bytearray()

        def wait_for(token):
            deadline = time.monotonic() + 8
            while token not in received and time.monotonic() < deadline:
                if select.select([master], [], [], .1)[0]:
                    received.extend(os.read(master, 65536))
            self.assertIn(token, received)

        try:
            wait_for(b"PORTALS 5/5")
            os.write(master, b"\r")
            wait_for(b"Preview ready.")
            os.write(master, b"g")
            wait_for(b"EXPORTED 7 files")
            self.assertEqual(len(list(output.iterdir())), 7)
            os.write(master, b"\x1bOP")  # POSIX F1, including its leading O.
            wait_for(b"KEYBOARD HELP")
            os.write(master, b"\x1bq")  # Esc then Q must not swallow Q.
            self.assertEqual(process.wait(timeout=5), 0)
            wait_for(b"\x1b[?1049l")
            self.assertEqual(termios.tcgetattr(slave), original)
        finally:
            if process.poll() is None:
                process.terminate()
                process.wait(timeout=5)
            os.close(master)
            os.close(slave)


if __name__ == "__main__":
    unittest.main()
