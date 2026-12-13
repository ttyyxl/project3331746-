"""Host-only subprocess fixtures.  None of these tests execute QEMU/RV64."""

import importlib.util
from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock

spec = importlib.util.spec_from_file_location("boot_runner", Path(__file__).with_name("runner.py"))
runner = importlib.util.module_from_spec(spec)
spec.loader.exec_module(runner)


class BootRunnerTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory(prefix="litheos-runner-test-")
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)

    def capture(self, source, **kwargs):
        return runner.capture([sys.executable, "-u", "-c", source], self.root,
                              self.root / "serial.log", 2,
                              success_pattern="READY", panic_pattern="PANIC", **kwargs)

    def test_success_marker_and_raw_log(self):
        result = self.capture("print('READY', flush=True)")
        self.assertEqual(result["status"], "MATCH")
        self.assertIn(b"READY", (self.root / "serial.log").read_bytes())

    def test_split_marker(self):
        result = self.capture("import time; print('REA',end='',flush=True); time.sleep(.05); print('DY',flush=True)")
        self.assertEqual(result["status"], "MATCH")

    def test_panic_takes_precedence(self):
        result = self.capture("print('READY PANIC',flush=True)")
        self.assertEqual(result["status"], "PANIC")

    def test_split_panic_line(self):
        result = self.capture(
            "import time; print('PANIC: spin_lock: recursi', end='', flush=True); "
            "time.sleep(.1); print('ve lock', flush=True); time.sleep(10)")
        self.assertEqual(result["status"], "PANIC")
        self.assertIn(b"PANIC: spin_lock: recursive lock" + bytes([10]),
                      (self.root / "serial.log").read_bytes())

    def test_panic_without_newline_is_bounded(self):
        result = self.capture(
            "import time; print('PANIC: incomplete', end='', flush=True); time.sleep(10)")
        self.assertEqual(result["status"], "PANIC")
        self.assertLess(result["duration_ms"], 1800)
        self.assertIn(b"PANIC: incomplete",
                      (self.root / "serial.log").read_bytes())

    def test_timeout(self):
        result = runner.capture([sys.executable, "-c", "import time; time.sleep(10)"],
                                self.root, self.root / "serial.log", .1)
        self.assertEqual(result["status"], "TIMEOUT")

    def test_exit_zero_without_marker_is_not_match(self):
        result = self.capture("print('no boot proof')")
        self.assertEqual(result["status"], "EXIT")
        self.assertEqual(result["returncode"], 0)

    def test_missing_executable(self):
        result = runner.capture([str(self.root / "missing.exe")], self.root,
                                self.root / "serial.log", 1)
        self.assertEqual(result["status"], "ENV_ERROR")

    def test_missing_makefile_is_environment_error(self):
        out = self.root / "run"
        result = runner.run_case(self.root, {}, out)
        self.assertEqual(result["status"], "ENV_ERROR")
        self.assertTrue((out / "result.json").is_file())

    def test_existing_output_is_preserved(self):
        out = self.root / "run"
        out.mkdir()
        marker = out / "keep"
        marker.write_text("keep", encoding="ascii")
        with self.assertRaises(FileExistsError):
            runner.run_case(self.root, {}, out)
        self.assertEqual(marker.read_text(), "keep")

    def test_target_batch_stops_after_first_failure(self):
        import run_b_target_cases as target
        repo = Path(__file__).resolve().parents[1]
        build_root = repo / "build"
        build_root.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="litheos-target-args-", dir=build_root) as temp:
            temp_root = Path(temp)
            out = temp_root / "batch"
            a_root = temp_root / "a"
            m_root = temp_root / "m"
            a3_root = temp_root / "a3"
            a_root.mkdir()
            m_root.mkdir()
            a3_root.mkdir()
            build_out = temp_root / "build"
            argv = ["run_b_target_cases.py", "--out", str(out),
                    "--build-out", str(build_out), "--a-root", str(a_root),
                    "--m-root", str(m_root), "--a3-root", str(a3_root)]
            with mock.patch.object(sys, "argv", argv):
                with mock.patch.object(target, "run_case",
                                       return_value={"status": "ENV_ERROR"}) as run:
                    self.assertEqual(target.main(), 1)
            self.assertEqual(run.call_count, 1)
            import json
            summary = json.loads((out / "summary.json").read_text(encoding="utf-8"))
            self.assertEqual(summary[0]["actual_status"], "ENV_ERROR")
            self.assertEqual([case["actual_status"] for case in summary[1:]], ["NOT_RUN"] * 10)



if __name__ == "__main__":
    unittest.main()
