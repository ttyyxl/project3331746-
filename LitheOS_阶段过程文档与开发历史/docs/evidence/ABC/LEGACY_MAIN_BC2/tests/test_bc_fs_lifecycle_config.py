"""Build/configuration guardrails for the isolated BC-03 lifecycle mode."""

import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]


class BCFsLifecycleConfigTests(unittest.TestCase):
    def test_mode_links_fs_and_keeps_disk_mount(self):
        makefile = (ROOT / "Makefile").read_text(encoding="utf-8")
        self.assertIn("bc-fs-lifecycle", makefile)
        self.assertIn("CFLAGS += -DB_C_FS", makefile)
        self.assertIn("SOURCES += kernel/fs.c", makefile)
        self.assertIn("RUN_DISK_IMAGE := base.img", makefile)
        self.assertIn(
            "-drive file=$(RUN_DISK_IMAGE),if=none,format=raw,id=hd0",
            makefile,
        )

    def test_init_process_gets_owned_root_cwd_before_publication(self):
        init = (ROOT / "kernel/init.c").read_text(encoding="utf-8")
        self.assertIn("proc_init_cwd(p)", init)
        self.assertLess(init.index("proc_init_cwd(p)"),
                        init.index("proc_publish_runnable(p)"))
        error_path = init[init.index("if (error != 0) {"):init.index("*out = p;")]
        self.assertIn("proc_drop_c_resources(p)", error_path)
        self.assertLess(error_path.index("proc_drop_c_resources(p)"),
                        error_path.index("proc_unbind_aspace(p)"))
        self.assertIn("void proc_drop_c_resources(struct proc *p)",
                      (ROOT / "kernel/proc.c").read_text(encoding="utf-8"))

    def test_fork_and_reaper_use_fs_reference_contract(self):
        proc = (ROOT / "kernel/proc.c").read_text(encoding="utf-8")
        self.assertIn("inode_get(cwd)", proc)
        self.assertIn("file_get(fds[fd])", proc)
        self.assertIn("proc_detach_c_resources_locked", proc)
        self.assertIn("file_put(fds[fd])", proc)
        self.assertIn("inode_put(cwd)", proc)


    def test_regression_uses_disposable_disk_image(self):
        makefile = (ROOT / "Makefile").read_text(encoding="utf-8")
        self.assertIn("RUN_DISK_IMAGE := base.img", makefile)
        self.assertIn("ifeq ($(MODE),bc-fs-regression)", makefile)
        self.assertIn(
            "RUN_DISK_IMAGE := $(BUILD)/fs-regression.img",
            makefile,
        )
        self.assertIn("cp base.img $(RUN_DISK_IMAGE)", makefile)


if __name__ == "__main__":
    unittest.main()
