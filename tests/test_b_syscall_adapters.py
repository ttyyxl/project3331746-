"""Regression checks for B-owned filesystem syscall adapters."""
from pathlib import Path
import shutil
import tempfile
import subprocess
import unittest

ROOT = Path(__file__).resolve().parents[1]


class BSyscallAdapterTests(unittest.TestCase):
    def test_fd_ownership(self):
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "fd"
            subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                            "-DFD_LIFE_HOST", "-Itests/b_contract", "-Iinclude",
                            "-ffunction-sections", "-Wl,--gc-sections", "kernel/fd.c",
                            "tests/b_fd_contract.c", "-o", exe], cwd=ROOT, check=True)
            subprocess.run([exe], check=True)

    def test_fsstat_rejects_invalid_provider_output_before_copyout(self):
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "fsstat"
            subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                            "-DB_C_FS_MOUNT", "-Itests/b_contract", "-Iinclude",
                            "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections",
                            "tests/b_fsstat_host.c", "-o", exe], cwd=ROOT, check=True)
            subprocess.run([exe], check=True)

    def test_open_adapter_uses_only_public_c_file_api(self):
        src = (ROOT / "kernel/syscall.c").read_text()
        start = src.index("static int64_t sys_open(")
        end = src.index("static int64_t sys_mutate(", start)
        body = src[start:end]
        self.assertIn("copyinstr(p->aspace, path, user_path, sizeof(path))", body)
        reserve = body.index("fd_reserve_one(p)")
        opened = body.index("fs_open_flags(p->cwd, path, flags, &f)")
        self.assertLess(reserve, opened)
        self.assertIn("if (fd < 0) return fd", body[reserve:opened])
        self.assertLess(opened, body.index("fd_commit_one(p, fd, f)"))
        self.assertIn("fd_cancel_pair(p, cancel)", body)
        self.assertIn("file_put(f)", body)
        self.assertNotIn("struct inode", body)
        self.assertNotIn("disk_inode", body)
        self.assertIn("3u | O_CREATE | O_TRUNC", body)

    def test_open_dispatch_is_gated_by_filesystem_integration(self):
        src = (ROOT / "kernel/syscall.c").read_text()
        self.assertIn("case SYS_OPEN:\n#ifdef B_C_FS_MOUNT\n        tf->a0 = (uint64_t)sys_open(tf->a0, tf->a1);", src)

    def test_chdir_adapter_checks_current_process_before_user_copy(self):
        src = (ROOT / "kernel/syscall.c").read_text()
        start = src.index("    case SYS_CHDIR:")
        end = src.index("    case SYS_FSTAT:", start)
        body = src[start:end]
        guard = body.index("if (p == NULL || p->aspace == NULL)")
        copy = body.index("copyinstr(p->aspace")
        self.assertLess(guard, copy)
        self.assertIn("-EINVAL", body[guard:copy])

    def test_redirection_closes_unexpectedly_allocated_fd(self):
        src = (ROOT / "user/foreground.c").read_text()
        start = src.index("static int redirect(")
        end = src.index("static _Noreturn void launch", start)
        body = src[start:end]
        self.assertIn("close_result != -EBADF", body)
        self.assertIn("if (fd != target)", body)
        self.assertIn("(void)close(fd)", body)

    def test_b_syscall_source_compiles_with_fs_adapter_enabled(self):
        cc = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
        if not cc:
            self.skipTest("no host C compiler available")
        cmd = [cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-fsyntax-only",
               "-DB_C_FS_MOUNT", "-Itests/b_contract", "-Iinclude", "kernel/syscall.c",
               "kernel/fd.c", "kernel/pipe_file.c", "kernel/proc.c", "kernel/init.c"]
        subprocess.run(cmd, cwd=ROOT, check=True)


if __name__ == "__main__":
    unittest.main()
