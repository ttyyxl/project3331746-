from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]


class BCFsProbeConfigTests(unittest.TestCase):
    def test_probe_mode_links_real_filesystem_and_mounts_disk(self):
        makefile = (ROOT / "Makefile").read_text()
        main = (ROOT / "kernel/main.c").read_text()
        self.assertIn("bc-fs-probe", makefile)
        self.assertIn("SOURCES += kernel/fs.c", makefile)
        self.assertIn("-DB_C_FS_PROBE", makefile)
        self.assertIn("RUN_DISK_IMAGE := base.img", makefile)
        self.assertIn(
            "-drive file=$(RUN_DISK_IMAGE),if=none,format=raw,id=hd0",
            makefile,
        )
        self.assertIn("-device virtio-blk-device,drive=hd0", makefile)
        self.assertIn("if (fs_init() != 0)", main)
        self.assertIn("fs_root()", main)
        self.assertIn("fs_isdir(root)", main)

    def test_c_filesystem_sources_are_present(self):
        self.assertTrue((ROOT / "include/kernel/fs.h").is_file())
        self.assertTrue((ROOT / "kernel/fs.c").is_file())


if __name__ == "__main__":
    unittest.main()
