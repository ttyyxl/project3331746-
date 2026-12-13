"""Host-only tests for B user tick accounting and deferred round-robin preemption."""

import pathlib
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]


class HostTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.cc = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
        if not cls.cc:
            raise unittest.SkipTest("no host C compiler available")
        cls.temp = tempfile.TemporaryDirectory(prefix="litheos-proc-timeslice-selftest-")
        cls.exe = pathlib.Path(cls.temp.name) / "proc-timeslice-selftest"
        command = [
            cls.cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2",
            "-I" + str(ROOT / "tests/host_include"),
            "-I" + str(ROOT / "include"),
            str(ROOT / "kernel/proc.c"),
            str(ROOT / "kernel/runqueue.c"),
            str(ROOT / "tests/proc_kstack_host_support.c"),
            str(ROOT / "tests/proc_timeslice_host_selftest.c"),
            "-o", str(cls.exe),
        ]
        subprocess.run(command, check=True, cwd=ROOT)

    @classmethod
    def tearDownClass(cls):
        if hasattr(cls, "temp"):
            cls.temp.cleanup()

    def test_protocol(self):
        result = subprocess.run(
            [str(self.exe)], cwd=ROOT, text=True,
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, check=False
        )
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertIn("PROC_TIMESLICE_PREEMPT_HOST_SELFTEST: PASS", result.stdout)


    def test_reject_invalid_timer_origin(self):
        for arg, message in (("foreign", "invalid user return context"),
                             ("kernel", "invalid user timer privilege"),
                             ("sie", "invalid user timer privilege")):
            with self.subTest(arg=arg):
                r = subprocess.run([str(self.exe), arg], capture_output=True,
                                   text=True, timeout=10)
                self.assertEqual(r.returncode, 90, r.stderr)
                self.assertIn(message, r.stderr)


if __name__ == "__main__":
    unittest.main()
