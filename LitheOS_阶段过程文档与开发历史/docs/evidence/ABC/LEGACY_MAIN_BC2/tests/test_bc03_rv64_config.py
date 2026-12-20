"""Guardrails for the real-filesystem RV64 BC-03 acceptance target."""

from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]


class BC03RV64ConfigTests(unittest.TestCase):
    def test_dedicated_mode_links_real_fs_and_test_hooks(self):
        makefile = (ROOT / "Makefile").read_text(encoding="utf-8")
        self.assertIn("bc-fs-lifecycle-rv64", makefile)
        self.assertIn("-DBC03_RV64_TEST", makefile)
        self.assertIn("SOURCES += kernel/fs.c tests/bc03_rv64.c", makefile)
        self.assertIn("INIT_USER_SOURCE := tests/bc03_rv64_init.c", makefile)
        self.assertIn("RUN_DISK_IMAGE := base.img", makefile)
        self.assertIn(
            "-drive file=$(RUN_DISK_IMAGE),if=none,format=raw,id=hd0",
            makefile,
        )
        self.assertIn("-device virtio-blk-device,drive=hd0", makefile)

    def test_test_hooks_are_compile_time_isolated(self):
        proc = (ROOT / "kernel/proc.c").read_text(encoding="utf-8")
        init = (ROOT / "kernel/init.c").read_text(encoding="utf-8")
        internal = (ROOT / "kernel/proc_internal.h").read_text(encoding="utf-8")
        self.assertIn("#ifdef BC03_RV64_TEST", proc)
        self.assertIn("bc03_rv64_after_fork(parent, child)", proc)
        self.assertIn("bc03_rv64_after_reap(reaped_pid, orphan_reclaimed)", proc)
        self.assertIn("bc03_rv64_after_wait(pid, status)", proc)
        self.assertIn("bc03_rv64_prepare_init(p)", init)
        self.assertIn("#ifdef BC03_RV64_TEST", internal)

    def test_real_disk_user_workload_exercises_wait_and_orphan(self):
        workload = (ROOT / "tests/bc03_rv64_init.c").read_text(encoding="utf-8")
        self.assertIn("SYS_FORK", workload)
        self.assertIn("SYS_WAIT", workload)
        self.assertIn("SYS_SLEEP", workload)
        self.assertIn("return 31;", workload)
        self.assertIn("return 42;", workload)

    def test_kernel_test_opens_and_reads_a_real_disk_file(self):
        test = (ROOT / "tests/bc03_rv64.c").read_text(encoding="utf-8")
        self.assertIn("fs_unlink(BC03_TEST_PATH)", test)
        self.assertIn("create(BC03_TEST_PATH, 1)", test)
        self.assertIn("fs_write(ip", test)
        self.assertIn("fs_open(BC03_TEST_PATH, 1)", test)
        self.assertIn("fs_fread(f", test)
        self.assertIn("file_get", (ROOT / "kernel/proc.c").read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
