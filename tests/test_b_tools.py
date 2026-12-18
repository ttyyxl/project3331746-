"""Exercise the real bin/init ELF and the read-only verification CLI."""
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

from tools.check_user_elf import check_elf

ROOT = Path(__file__).resolve().parents[1]


class BTools(unittest.TestCase):
    def test_help_is_not_a_run(self):
        with tempfile.TemporaryDirectory() as out:
            result = subprocess.run([sys.executable, '-B', 'tools/verify_b_closure.py',
                                     '--out-parent', out, '--help'], cwd=ROOT,
                                    check=True, capture_output=True, timeout=5)
            self.assertIn(b'usage:', result.stdout)
            self.assertEqual(list(Path(out).iterdir()), [])

    def test_empty_load_checks(self):
        with tempfile.TemporaryDirectory() as out:
            elf = Path(out)/'bin/init'
            subprocess.run(['make', '-C', 'user', 'OUT='+out, str(elf)],
                           cwd=ROOT, check=True, stdout=subprocess.PIPE)
            data = elf.read_bytes()
        check_elf(data)
        off = struct.unpack_from('<Q', data, 32)[0]
        count = struct.unpack_from('<H', data, 56)[0]
        # Convert the non-executable RW segment into a GNU ld empty placeholder.
        slot = next(i for i in range(off, off+56*count, 56)
                    if struct.unpack_from('<II', data, i) == (1, 6))
        fixture = bytearray(data)
        struct.pack_into('<QQQQQ', fixture, slot+8, 176, 0, 0, 0, 0)
        check_elf(fixture)
        for field, value in [(4, 7), (8, len(data)+1), (32, 1), (40, 1), (48, 3)]:
            with self.subTest(field=field), self.assertRaises(ValueError):
                bad = fixture.copy()
                struct.pack_into('<I' if field == 4 else '<Q', bad, slot+field, value)
                check_elf(bad)
