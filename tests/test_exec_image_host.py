"""Host tests for B's ELF-image exec preparation, argv stack and rollback."""

import pathlib
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]


class ExecImageHostTests(unittest.TestCase):
    def test_exec_image_argv_and_failure_rollback(self):
        cc = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
        if not cc:
            self.skipTest("no host C compiler available")
        with tempfile.TemporaryDirectory(prefix="litheos-exec-image-host-") as tmp:
            exe = pathlib.Path(tmp) / "exec-image-selftest"
            command = [
                cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2",
                "-I" + str(ROOT / "tests/host_include"),
                "-I" + str(ROOT / "include"),
                str(ROOT / "kernel/exec.c"),
                str(ROOT / "tests/exec_image_host_selftest.c"),
                "-o", str(exe),
            ]
            subprocess.run(command, check=True, cwd=ROOT, timeout=60)
            result = subprocess.run([str(exe)], cwd=ROOT, text=True,
                                    stdout=subprocess.PIPE,
                                    stderr=subprocess.STDOUT, check=False,
                                    timeout=15)
            self.assertEqual(result.returncode, 0, result.stdout)
            self.assertIn("EXEC_IMAGE_HOST_SELFTEST: PASS", result.stdout)


if __name__ == "__main__":
    unittest.main()
