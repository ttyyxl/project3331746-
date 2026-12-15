"""Compile and exercise the real sync.c on the host with an IRQ model."""

import pathlib
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
EXPECTED = {
    "recursive": "spin_lock: recursive lock",
    "unheld": "spin_unlock: IRQ nesting underflow/unheld lock",
    "null-init": "spin_init: null lock",
    "null-lock": "spin_lock: null lock",
    "null-unlock": "spin_unlock: null lock",
    "null-holding": "spin_holding: null lock",
    "enable-then-lock": "spin: SIE enabled inside critical section",
    "enable-then-unlock": "spin_unlock: SIE enabled while locked",
    "scheduler-sie-enabled": "scheduler: SIE must be disabled",
    "scheduler-lock-held": "scheduler: spinlock nesting must be zero",
}


class SyncHostTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.cc = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
        if not cls.cc:
            raise unittest.SkipTest("no host C compiler available")
        cls.temp = tempfile.TemporaryDirectory(prefix="litheos-sync-host-")
        cls.exe = pathlib.Path(cls.temp.name) / "sync-selftest"
        command = [
            cls.cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2",
            "-I" + str(ROOT / "tests/host_include"),
            "-I" + str(ROOT / "include"),
            str(ROOT / "kernel/sync.c"),
            str(ROOT / "tests/sync_host_selftest.c"),
            "-o", str(cls.exe),
        ]
        subprocess.run(command, check=True, cwd=ROOT)

    @classmethod
    def tearDownClass(cls):
        if hasattr(cls, "temp"):
            cls.temp.cleanup()

    def run_case(self, case):
        return subprocess.run([str(self.exe), case], cwd=ROOT, text=True,
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                              check=False)

    def test_real_sync_implementation_nested_irq_semantics(self):
        result = self.run_case("normal")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertIn("SYNC_HOST_SELFTEST: PASS", result.stdout)

    def test_invalid_operations_are_diagnosed(self):
        for case, expected in EXPECTED.items():
            with self.subTest(case=case):
                result = self.run_case(case)
                self.assertEqual(result.returncode, 0, result.stdout)
                self.assertIn("PANIC_CASE: " + expected, result.stdout)


if __name__ == "__main__":
    unittest.main()
