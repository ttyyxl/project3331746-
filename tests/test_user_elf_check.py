"""Synthetic ELF fixtures for the host checker; no target compiler or execution."""

import importlib.util
from pathlib import Path
import struct
import unittest

path = Path(__file__).resolve().parents[1] / "tools" / "check_user_elf.py"
spec = importlib.util.spec_from_file_location("elf_check", path)
checker = importlib.util.module_from_spec(spec)
spec.loader.exec_module(checker)


def synthetic_elf():
    data = bytearray(0x12c0)
    ident = b"\x7fELF\x02\x01\x01" + bytes(9)
    struct.pack_into("<16sHHIQQQIHHHHHH", data, 0, ident, 2, 243, 1,
                     0x1000, 64, 0x1200, 0, 64, 56, 1, 64, 3, 0)
    struct.pack_into("<IIQQQQQQ", data, 64, 1, 5, 0x1000, 0x1000, 0x1000, 4, 4, 4096)
    strings = b"\0_start\0__global_pointer$\0main\0"
    data[0x1180:0x1180 + len(strings)] = strings
    for index, (name, section, value) in enumerate([
            (0, 0, 0), (1, 1, 0x1000), (8, 0xfff1, 0x2800), (26, 1, 0x1000)]):
        struct.pack_into("<IBBHQQ", data, 0x1100 + index * 24,
                         name, 0, 0, section, value, 0)
    struct.pack_into("<IIQQQQIIQQ", data, 0x1240, 0, 2, 0, 0, 0x1100, 96, 2, 0, 8, 24)
    struct.pack_into("<IIQQQQIIQQ", data, 0x1280, 0, 3, 0, 0, 0x1180, len(strings), 0, 0, 1, 0)
    return data


class UserElfCheckerTests(unittest.TestCase):
    def test_synthetic_schema(self):
        result = checker.check_elf(synthetic_elf())
        self.assertEqual(result["type"], "ET_EXEC")
        self.assertEqual(result["u_mode_execution"], "NOT_RUN")

    def test_truncated_file(self):
        with self.assertRaises(ValueError):
            checker.check_elf(synthetic_elf()[:100])

    def test_wrong_machine(self):
        data = synthetic_elf()
        struct.pack_into("<H", data, 18, 62)
        with self.assertRaisesRegex(ValueError, "RISC-V"):
            checker.check_elf(data)

    def test_dynamic_segment(self):
        data = synthetic_elf()
        struct.pack_into("<I", data, 64, 2)
        with self.assertRaisesRegex(ValueError, "dynamic"):
            checker.check_elf(data)

    def test_writable_executable_segment(self):
        data = synthetic_elf()
        struct.pack_into("<I", data, 68, 7)
        with self.assertRaisesRegex(ValueError, "W\\+X"):
            checker.check_elf(data)

    def test_nonexecutable_entry(self):
        data = synthetic_elf()
        struct.pack_into("<I", data, 68, 4)
        with self.assertRaisesRegex(ValueError, "entry"):
            checker.check_elf(data)

    def test_undefined_symbol(self):
        data = synthetic_elf()
        struct.pack_into("<H", data, 0x1100 + 3 * 24 + 6, 0)
        with self.assertRaisesRegex(ValueError, "undefined"):
            checker.check_elf(data)

    def test_wrong_float_abi(self):
        data = synthetic_elf()
        struct.pack_into("<I", data, 48, 4)
        with self.assertRaisesRegex(ValueError, "soft-float"):
            checker.check_elf(data)


if __name__ == "__main__":
    unittest.main()
