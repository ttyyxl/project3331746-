import subprocess
import tempfile
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]


class ElfLoaderHostTests(unittest.TestCase):
    def test_loader_maps_segments_bss_stack_and_rejects_invalid_images(self):
        with tempfile.TemporaryDirectory(prefix="litheos-elf-") as temp:
            executable = Path(temp) / "elf_loader_host_selftest"
            command = [
                "gcc",
                "-std=c11",
                "-Wall",
                "-Wextra",
                "-Werror",
                "-O2",
                "-I",
                str(ROOT / "include"),
                "-I",
                str(ROOT / "mm"),
                str(ROOT / "tests" / "elf_loader_host_selftest.c"),
                str(ROOT / "mm" / "elf.c"),
                "-o",
                str(executable),
            ]
            subprocess.run(command, cwd=ROOT, check=True)
            result = subprocess.run(
                [str(executable)],
                cwd=ROOT,
                check=True,
                capture_output=True,
                text=True,
            )
            self.assertIn("ELF loader host selftest: PASS", result.stdout)


if __name__ == "__main__":
    unittest.main()
