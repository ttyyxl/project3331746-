"""Host integration tests for B process publication and ready-queue invariants."""

import pathlib
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]


class ProcRunqueueIntegrationHostTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.cc = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
        if not cls.cc:
            raise unittest.SkipTest("no host C compiler available")
        cls.temp = tempfile.TemporaryDirectory(prefix="litheos-proc-runqueue-host-")
        cls.exe = pathlib.Path(cls.temp.name) / "proc-runqueue-selftest"
        command = [
            cls.cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2",
            "-I" + str(ROOT / "tests/host_include"),
            "-I" + str(ROOT / "include"),
            str(ROOT / "kernel/proc.c"),
            str(ROOT / "kernel/runqueue.c"),
            str(ROOT / "tests/proc_kstack_host_support.c"),
            str(ROOT / "tests/proc_runqueue_host_selftest.c"),
            "-o", str(cls.exe),
        ]
        subprocess.run(command, check=True, cwd=ROOT)

    @classmethod
    def tearDownClass(cls):
        if hasattr(cls, "temp"):
            cls.temp.cleanup()

    def test_process_publication_and_ready_queue_invariants(self):
        result = subprocess.run(
            [str(self.exe)], cwd=ROOT, text=True,
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, check=False
        )
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertIn("PROC_RUNQUEUE_INTEGRATION_HOST_SELFTEST: PASS", result.stdout)


if __name__ == "__main__":
    unittest.main()
