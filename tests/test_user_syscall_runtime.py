"""Source-level contract checks for the minimal RV64 user syscall runtime."""

from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[1]


class UserSyscallRuntimeTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.source = (ROOT / "user" / "syscall.c").read_text(encoding="utf-8")
        cls.header = (ROOT / "user" / "include" / "ulib.h").read_text(encoding="utf-8")
        cls.crt0 = (ROOT / "user" / "crt0.S").read_text(encoding="utf-8")
        cls.makefile = (ROOT / "user" / "Makefile").read_text(encoding="utf-8")
        cls.probe = (ROOT / "user" / "syscall_probe.c").read_text(encoding="utf-8")

    def test_syscall_register_abi(self):
        for reg in ("a0", "a1", "a2", "a3", "a4", "a5", "a7"):
            self.assertRegex(self.source, rf'__asm__\("{reg}"\)')
        self.assertIn('"ecall"', self.source)
        self.assertIn('"memory"', self.source)
        self.assertIn('"+r"(a0)', self.source)

    def test_wrappers_use_frozen_syscall_numbers(self):
        expected = {
            "getpid": "SYS_GETPID",
            "fork": "SYS_FORK",
            "wait": "SYS_WAIT",
            "sbrk": "SYS_SBRK",
            "sleep": "SYS_SLEEP",
            "uptime": "SYS_UPTIME",
            "ps": "SYS_PS",
            "meminfo": "SYS_MEMINFO",
            "exit": "SYS_EXIT",
            "exec": "SYS_EXEC",
            "open": "SYS_OPEN",
            "read": "SYS_READ",
            "write": "SYS_WRITE",
            "close": "SYS_CLOSE",
            "dup": "SYS_DUP",
            "pipe": "SYS_PIPE",
            "mkdir": "SYS_MKDIR",
            "unlink": "SYS_UNLINK",
            "chdir": "SYS_CHDIR",
            "fstat": "SYS_FSTAT",
            "getdents": "SYS_GETDENTS",
            "fsstat": "SYS_FSSTAT",
        }
        for function, number in expected.items():
            with self.subTest(function=function):
                body = re.search(
                    rf'\b{re.escape(function)}\s*\([^)]*\)\s*\{{(.*?)\n\}}',
                    self.source,
                    re.S,
                )
                self.assertIsNotNone(body)
                self.assertIn(number, body.group(1))

    def test_public_api_types(self):
        for declaration in (
            "pid_t getpid(void);",
            "pid_t fork(void);",
            "pid_t wait(int *status);",
            "int64_t sbrk(int64_t delta);",
            "int sleep(uint64_t ticks);",
            "uint64_t uptime(void);",
            "ssize_t ps(struct procinfo_v1 *dst, size_t capacity);",
            "int meminfo(struct meminfo_v1 *out);",
            "_Noreturn void exit(int status);",
        ):
            self.assertIn(declaration, self.header)

    def test_startup_routes_main_status_through_exit_wrapper(self):
        self.assertIn("call main", self.crt0)
        self.assertIn("call exit", self.crt0)
        self.assertNotIn("ecall", self.crt0)

    def test_probe_exercises_all_p3_01_calls(self):
        for name in ("getpid(", "uptime(", "sleep(", "ps("):
            self.assertIn(name, self.probe)
        self.assertIn("entries[i].pid == self", self.probe)

    def test_production_init_exercises_heap_fork_wait_and_rollback(self):
        init = (ROOT / "user" / "init.c").read_text(encoding="utf-8")
        for token in (
            "sbrk(0)", "sbrk(16)", "sbrk(-16)", "sbrk(INT64_MAX)",
            "fork()", "wait((int *)(uintptr_t)0x1000)", "wait(&status)",
            "wait(0)", "status != 42", "child_value", "parent_value",
        ):
            with self.subTest(token=token):
                self.assertIn(token, init)
        self.assertIn("return 7;", init)

    def test_production_init_exercises_meminfo_syscall(self):
        init = (ROOT / "user" / "init.c").read_text(encoding="utf-8")
        syscall = (ROOT / "kernel" / "syscall.c").read_text(encoding="utf-8")
        for token in (
            "meminfo(&memory)", "memory.version != UAPI_VERSION",
            "memory.size != sizeof(memory)",
            "memory.allocated_pages != memory.total_pages - memory.free_pages",
            "meminfo((struct meminfo_v1 *)(uintptr_t)0x1000)",
        ):
            with self.subTest(token=token):
                self.assertIn(token, init)
        self.assertIn("case SYS_MEMINFO:", syscall)
        self.assertIn("mem_stats(&snapshot);", syscall)
        self.assertIn("copyout(proc_aspace(p), dst, &snapshot, sizeof(snapshot))", syscall)

    def test_production_init_exercises_multi_process_scheduling_stress(self):
        init = (ROOT / "user" / "init.c").read_text(encoding="utf-8")
        for token in (
            "#define B02_CHILD_COUNT 3",
            "#define B02_PS_CAPACITY (B02_CHILD_COUNT + 1)",
            "batch_result = run_process_batch(",
            "uptime() - start < 7",
            "snapshot[j].context_switches >= 2",
            "sleep((uint64_t)(2 + worker_id))",
            "snapshot[i].ppid != parent_pid",
            "wait(&status)",
            "wait(0) != -(pid_t)ECHILD",
            "round * 10U",
            "last_child_pid",
        ):
            with self.subTest(token=token):
                self.assertIn(token, init)
        self.assertEqual(
            len(re.findall(r"(?m)^\s*(?:int\s+)?batch_result = run_process_batch\(", init)),
            2,
        )

    def test_production_init_emits_phase3_acceptance_markers(self):
        trace = (ROOT / "kernel" / "init.c").read_text(encoding="utf-8")
        self.assertIn(
            "P3-03-B02: multi-process scheduling stress PASS\\n", trace
        )
        self.assertIn(
            "P3-03-B02: multi-process scheduling stress FAIL\\n", trace
        )
        self.assertIn("P3-03-B01: user process runtime PASS\\n", trace)
        self.assertIn(
            "P3-03-B03: process capacity and orphan reaping PASS\\n", trace
        )
        self.assertIn(
            "P3-03-B03: process capacity and orphan reaping FAIL\\n", trace
        )

    def test_production_init_exercises_process_table_capacity(self):
        init = (ROOT / "user" / "init.c").read_text(encoding="utf-8")
        proc_header = (ROOT / "include" / "kernel" / "proc.h").read_text(
            encoding="utf-8"
        )
        self.assertRegex(proc_header, r"(?m)^#define NPROC 32$")
        for token in (
            "#define B03_PROCESS_CAPACITY 32",
            "#define B03_CHILD_COUNT (B03_PROCESS_CAPACITY - 1)",
            "run_process_capacity_probe(",
            "exit(160 + i)",
            "ps(snapshot, B03_PROCESS_CAPACITY)",
            "fork()",
            "overflow != -(pid_t)EAGAIN",
            "status != 160 + (int)child_index",
            "wait(0) != -(pid_t)ECHILD",
            "pid_t recovered = fork()",
        ):
            with self.subTest(token=token):
                self.assertIn(token, init)
        self.assertEqual(init.count("run_process_capacity_probe("), 2)

    def test_production_init_exercises_orphan_reaping(self):
        init = (ROOT / "user" / "init.c").read_text(encoding="utf-8")
        for token in (
            "run_orphan_reap_probe(",
            "pid_t grandchild = fork()",
            "sleep(B03_ORPHAN_SLEEP_TICKS)",
            "exit(233)",
            "snapshot[i].ppid == parent_pid", "wait(&child_status) != orphan_pid",
            "sleep(B03_ORPHAN_PARENT_SLEEP_TICKS)",
            "orphan_pid <= child",
        ):
            with self.subTest(token=token):
                self.assertIn(token, init)
        self.assertEqual(init.count("run_orphan_reap_probe("), 2)

    def test_production_init_validates_process_snapshot_accounting(self):
        init = (ROOT / "user" / "init.c").read_text(encoding="utf-8")
        for token in (
            "static bool process_name_is_init",
            "static bool valid_process_record",
            "static bool valid_init_running_record",
            "entry->state >= B09_PROC_STATE_RUNNABLE",
            "entry->state <= B09_PROC_STATE_ZOMBIE",
            "entry->context_switches > 0",
            "snapshot[j].user_ticks > 0",
            "snapshot[j].context_switches >= 2",
            "process_name_is_init(entry->name)",
            "valid_init_running_record(&entries[0], self)",
        ):
            with self.subTest(token=token):
                self.assertIn(token, init)

        self.assertIn("mapped_bytes(child) != 0", init)
        self.assertIn("mapped_bytes(getpid()) != base_bytes + 8192", init)
        self.assertIn("mapped_bytes(self) != base_bytes + 4096", init)

    def test_production_init_emits_b09_b10_acceptance_markers(self):
        verify = (ROOT / "tests/b_verify.c").read_text()
        self.assertLess(verify.index("phase = DONE"), verify.index("P3-03-B10:"))
        self.assertNotIn("closure PASS", (ROOT / "kernel/init.c").read_text())
        trace = (ROOT / "kernel" / "init.c").read_text(encoding="utf-8")
        self.assertIn(
            "P3-03-B09: process snapshot accounting PASS\\n", trace
        )
        self.assertIn(
            "P3-03-B09: process snapshot accounting FAIL\\n", trace
        )
        self.assertIn(
            "P3-03-B10: B-owned production runtime closure PASS\\n", verify
        )
        self.assertIn(
            "P3-03-B10: B-owned production runtime closure FAIL\\n", trace
        )

    def test_makefile_builds_and_checks_both_elfs(self):
        self.assertIn("$(OUT)/init.elf $(OUT)/syscall_probe.elf", self.makefile)
        self.assertIn("$(OUT)/ulib.o", self.makefile)
        self.assertIn("check_user_elf.py $(OUT)/init.elf", self.makefile)
        self.assertIn("check_user_elf.py $(OUT)/syscall_probe.elf", self.makefile)
        self.assertIn("embed: $(OUT)/init_blob.o", self.makefile)


if __name__ == "__main__":
    unittest.main()
