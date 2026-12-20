"""Host protocol test for B's C-owned cwd/FD reference lifecycle."""

import pathlib
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]


class ProcFsLifecycleHostTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.cc = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
        if not cls.cc:
            raise unittest.SkipTest("no host C compiler available")
        cls.temp = tempfile.TemporaryDirectory(prefix="litheos-proc-fs-lifecycle-")
        cls.exe = pathlib.Path(cls.temp.name) / "proc-fs-lifecycle-selftest"
        command = [
            cls.cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2",
            "-DB_C_FS",
            "-I" + str(ROOT / "tests/host_include"),
            "-I" + str(ROOT / "include"),
            str(ROOT / "kernel/proc.c"),
            str(ROOT / "kernel/runqueue.c"),
            str(ROOT / "tests/proc_kstack_host_support.c"),
            str(ROOT / "tests/proc_fs_host_support.c"),
            str(ROOT / "tests/proc_fs_lifecycle_host_selftest.c"),
            "-o", str(cls.exe),
        ]
        subprocess.run(command, check=True, cwd=ROOT)

    @classmethod
    def tearDownClass(cls):
        if hasattr(cls, "temp"):
            cls.temp.cleanup()

    def test_cwd_fd_lifecycle(self):
        result = subprocess.run(
            [str(self.exe)], cwd=ROOT, text=True,
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, check=False
        )
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertIn("PROC_FS_LIFECYCLE_HOST_SELFTEST: PASS", result.stdout)


if __name__ == "__main__":
    unittest.main()
