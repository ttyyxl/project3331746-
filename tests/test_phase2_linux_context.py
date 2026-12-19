"""Exercise merged MM + B on Linux using native alternative stacks."""
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class RealMemoryLifecycle(unittest.TestCase):
    def test_real_mm_fork_blocking_wait_and_retry(self):
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "life"
            dep = Path(tmp) / "provider"
            subprocess.run([sys.executable, "-B", "tools/b_mm.py", dep], cwd=ROOT, check=True)
            sources = ["kernel/proc.c", "kernel/runqueue.c", "kernel/syscall.c",
                       "kernel/sync.c", dep / "mm/aspace.c", "mm/pt.c", "mm/uaccess.c",
                       "tests/phase2_linux_context.c",
                       "tests/phase2_linux_trampoline.c",
                       "tests/proc_phase2_rv64.c"]
            subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                            "-O2", "-DB_USER_BYTES", "-I"+str(dep/"include"), "-Imm", "-Iinclude", *sources, "-Wl,--wrap=arch_user_return",
                            "-Wl,--wrap=copyout", "-o", str(exe)], cwd=ROOT,
                           check=True, timeout=60)
            r = subprocess.run([str(exe)], capture_output=True, text=True, timeout=15)
            self.assertEqual(r.returncode, 0, r.stderr)
            self.assertIn("B_HOST_REAL_MM_LIFECYCLE: PASS", r.stdout)
