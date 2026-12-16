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
            "exit": "SYS_EXIT",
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

    def test_production_init_emits_p3_03_b02_acceptance_marker(self):
        trace = (ROOT / "kernel" / "init.c").read_text(encoding="utf-8")
        self.assertIn(
            "P3-03-B02: multi-process scheduling stress PASS\\n", trace
        )
        self.assertIn(
            "P3-03-B02: multi-process scheduling stress FAIL\\n", trace
        )
        self.assertIn("P3-03-B01: user process runtime PASS\\n", trace)

    def test_makefile_builds_and_checks_both_elfs(self):
        self.assertIn("$(OUT)/init.elf $(OUT)/syscall_probe.elf", self.makefile)
        self.assertIn("$(OUT)/ulib.o", self.makefile)
        self.assertIn("check_user_elf.py $(OUT)/init.elf", self.makefile)
        self.assertIn("check_user_elf.py $(OUT)/syscall_probe.elf", self.makefile)
        self.assertIn("embed: $(OUT)/init_blob.o", self.makefile)


if __name__ == "__main__":
    unittest.main()
