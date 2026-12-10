"""Compile public headers and assert the frozen v0.1 UAPI numbers/layouts."""

import pathlib
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
SOURCE = r'''
#include <kernel/proc.h>
#include <kernel/syscall.h>
#include <uapi/abi.h>
#include <uapi/errno.h>
#include <uapi/syscall.h>

_Static_assert(SYS_FORK == 1, "SYS_FORK ABI");
_Static_assert(SYS_EXIT == 2, "SYS_EXIT ABI");
_Static_assert(SYS_WAIT == 3, "SYS_WAIT ABI");
_Static_assert(SYS_EXEC == 4, "SYS_EXEC ABI");
_Static_assert(SYS_GETPID == 5, "SYS_GETPID ABI");
_Static_assert(SYS_SLEEP == 6, "SYS_SLEEP ABI");
_Static_assert(SYS_SBRK == 7, "SYS_SBRK ABI");
_Static_assert(SYS_UPTIME == 8, "SYS_UPTIME ABI");
_Static_assert(SYS_OPEN == 9, "SYS_OPEN ABI");
_Static_assert(SYS_READ == 10, "SYS_READ ABI");
_Static_assert(SYS_WRITE == 11, "SYS_WRITE ABI");
_Static_assert(SYS_CLOSE == 12, "SYS_CLOSE ABI");
_Static_assert(SYS_DUP == 13, "SYS_DUP ABI");
_Static_assert(SYS_PIPE == 14, "SYS_PIPE ABI");
_Static_assert(SYS_MKDIR == 15, "SYS_MKDIR ABI");
_Static_assert(SYS_UNLINK == 16, "SYS_UNLINK ABI");
_Static_assert(SYS_CHDIR == 17, "SYS_CHDIR ABI");
_Static_assert(SYS_FSTAT == 18, "SYS_FSTAT ABI");
_Static_assert(SYS_GETDENTS == 19, "SYS_GETDENTS ABI");
_Static_assert(SYS_MEMINFO == 20, "SYS_MEMINFO ABI");
_Static_assert(SYS_PS == 21, "SYS_PS ABI");
_Static_assert(SYS_FSSTAT == 22, "SYS_FSSTAT ABI");
_Static_assert(sizeof(struct trapframe) == 288, "trapframe ABI");
_Static_assert(sizeof(struct context) == 112, "context ABI");
_Static_assert(offsetof(struct trapframe, epc) == 32, "epc ABI");
_Static_assert(offsetof(struct trapframe, a0) == 112, "a0 ABI");
_Static_assert(sizeof(struct procinfo_v1) == 56, "procinfo ABI");
_Static_assert(sizeof(struct dirent_v1) == 40, "dirent ABI");
int litheos_abi_compile_probe(void) { return 0; }
'''


class AbiCompileTests(unittest.TestCase):
    def test_public_headers_compile_and_layouts_remain_frozen(self):
        cc = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
        if not cc:
            self.skipTest("no host C compiler available")
        with tempfile.TemporaryDirectory(prefix="litheos-abi-") as temp:
            source = pathlib.Path(temp) / "abi_probe.c"
            source.write_text(SOURCE, encoding="utf-8")
            subprocess.run([cc, "-std=c11", "-Wall", "-Wextra", "-Werror",
                            "-fsyntax-only", "-I" + str(ROOT / "include"),
                            str(source)], cwd=ROOT, check=True)


if __name__ == "__main__":
    unittest.main()
