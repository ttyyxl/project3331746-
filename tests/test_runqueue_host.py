"""Compile and test B's standalone FIFO/RR ready-queue policy module."""

import pathlib
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]


class RunqueueHostTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.cc = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
        if not cls.cc:
            raise unittest.SkipTest("no host C compiler available")
        cls.temp = tempfile.TemporaryDirectory(prefix="litheos-runqueue-host-")
        cls.exe = pathlib.Path(cls.temp.name) / "runqueue-selftest"
        command = [
            cls.cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2",
            "-I" + str(ROOT / "include"),
            str(ROOT / "kernel/runqueue.c"),
            str(ROOT / "tests/runqueue_host_selftest.c"),
            "-o", str(cls.exe),
        ]
        subprocess.run(command, check=True, cwd=ROOT)

    @classmethod
    def tearDownClass(cls):
        if hasattr(cls, "temp"):
            cls.temp.cleanup()

    def test_fifo_round_robin_queue_invariants(self):
        result = subprocess.run(
            [str(self.exe)], cwd=ROOT, text=True,
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, check=False
        )
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertIn("RUNQUEUE_HOST_SELFTEST: PASS", result.stdout)


if __name__ == "__main__":
    unittest.main()
