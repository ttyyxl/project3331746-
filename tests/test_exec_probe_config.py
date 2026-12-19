"""Static guardrails for the isolated RV64 Exec probe mode."""

import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]


class ExecProbeConfigTests(unittest.TestCase):
    def test_probe_isolated_from_production_sys_exec(self):
        makefile = (ROOT / "Makefile").read_text(encoding="utf-8")
        syscall = (ROOT / "kernel/syscall.c").read_text(encoding="utf-8")

        valid_modes = next(line for line in makefile.splitlines()
                           if line.startswith('VALID_MODES :='))
        self.assertIn('exec-probe', valid_modes.split(':=', 1)[1].split())
        self.assertIn("-DH2_EXEC_PROBE", makefile)
        self.assertIn("tests/exec_probe_kernel.c", makefile)
        self.assertIn("tests/exec_probe_target_image.S", makefile)
        self.assertIn("INIT_USER_SOURCE := tests/exec_probe_init.c", makefile)
        self.assertIn("#ifdef H2_EXEC_PROBE", syscall)
        self.assertIn("if (result == 1)\n                return;", syscall)
        self.assertIn("tf->a0 = enosys;", syscall)

    def test_probe_sources_exist(self):
        for relative in (
            "tests/exec_probe_kernel.c",
            "tests/exec_probe_init.c",
            "tests/exec_probe_target.c",
            "tests/exec_probe_target_image.S",
        ):
            self.assertTrue((ROOT / relative).is_file(), relative)


if __name__ == "__main__":
    unittest.main()
