"""Host protocol tests for atomic RUNNING-process exec binding replacement."""

import pathlib
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]


class ProcExecCommitHostTests(unittest.TestCase):
    def test_atomic_pair_replacement_and_ownership(self):
        cc = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
        if not cc:
            self.skipTest("no host C compiler available")
        with tempfile.TemporaryDirectory(prefix="litheos-proc-exec-commit-") as tmp:
            exe = pathlib.Path(tmp) / "proc-exec-commit-selftest"
            command = [
                cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2",
                "-I" + str(ROOT / "tests/host_include"),
                "-I" + str(ROOT / "include"),
                str(ROOT / "kernel/proc.c"),
                str(ROOT / "kernel/runqueue.c"),
                str(ROOT / "tests/proc_kstack_host_support.c"),
                str(ROOT / "tests/proc_exec_commit_host_selftest.c"),
                "-o", str(exe),
            ]
            subprocess.run(command, check=True, cwd=ROOT, timeout=60)
            result = subprocess.run([str(exe)], cwd=ROOT, text=True,
                                    stdout=subprocess.PIPE,
                                    stderr=subprocess.STDOUT, check=False,
                                    timeout=15)
            self.assertEqual(result.returncode, 0, result.stdout)
            self.assertIn("PROC_EXEC_COMMIT_HOST_SELFTEST: PASS", result.stdout)


if __name__ == "__main__":
    unittest.main()
