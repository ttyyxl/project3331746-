"""Verify the exact read-only A2 snapshot used by B's phase-two tests."""

import argparse
import hashlib
from pathlib import Path
import re
import sys

A2_COMMIT = "17058f02ee800e1f536132ea8630e6110cdf1245"
EXPECTED_SHA256 = {
    "include/kernel/arch.h": "ec07601f22c736ee5509e542ca0be32df354d29eb3e3fece51bcc6bdae4dd99a",
    "include/kernel/asm_offsets.h": "2d126dc1b6be1e72425b084d192b985e2dbaca766de31e5bc94319b422932e2c",
    "include/kernel/mm.h": "de2463db8b268a8ddf1ef62a673875f203141e1e5f31acf2d08e8754db0da8e6",
    "arch/riscv/entry.S": "497a6026abd8c9cf371d6952ecb1d6658cc307789e2fe3207c0b114431b69b3f",
    "arch/riscv/irq.c": "172b82876690f5a9d4d77ce0daaeda3330bad99acdc7f03aaa5719f2ceba11b6",
    "arch/riscv/timer.c": "a8ccefbf4b46a4b7d62d8245e45bdae4c9af8d07b4b498228f639b50ed93247c",
    "arch/riscv/trap.c": "0b3a15b1a5f526e560d8acc724e4a40a0334cc4289578436a9518543bff88d06",
    "arch/riscv/kernel_irq_entry.S": "88af991b29afbdb7084d13fb6be768b01ca1d02d14c35f0e3a2911ff1f75b2ec",
    "arch/riscv/trap_entry.S": "e207eba108e681e23c1c53f8f557c8a5302f6b3c94e98559359c4d70e469b5d1",
    "arch/riscv/context_switch.S": "a677115a3501440261193f7553695563355b20f7e30b60f6200761eec3cb2cbd",
    "arch/riscv/trampoline.S": "88e5002b5fc7f67d403691a5d63237915530a6ce0740328855c70fc734397439",
    "arch/riscv/kernel.ld": "8c61919e49db16506ee8af406487205b265fe64e77752c58cfc1b178eb763df0",
    "kernel/panic.c": "85c2ce5454f218dc5709ce8711447d31113a38e596b6122e1e09e9d5bedf6eb0",
    "kernel/uart.c": "84925be5975e75b9a8409a574f2470f33a4bb0e399ad88af8954e67d494cec78",
    "mm/page.c": "462339ba73490454e739e500ff1bef05ccceba029c758bf4caca718628d7c9b3",
    "tests/timer_proc_tick_test.c": "ae2af7600fd9c1b8d42f835f55db146cfe7404382979b1e35b615abbcc7ec926",
    "tests/timer_api_test.c": "61410915b6fde68f7999ccb07843f9b70a01068700e90165849b5c279feca19f",
    "include/kernel/uaccess.h": "ff97e84b2aa43a4bfa138699b23e0d152e959b233e6edf1e320b0245574721f2",
    "mm/uaccess.c": "81e1ebbbc894a1c07c44554c3ebf1140768ba216916a08d0f220213c9be49b79",
    "mm/aspace.c": "9a5e18dc88098fd2273cc7484cefff866766a6c05cddc1241aee85a9fcb637d0",
    "arch/riscv/proc_return.c": "6a37d9b785c85dce05b54b6c58b2a373175cc05c15fc8f56c0d7d174ba487f26",
    "arch/riscv/user_return.c": "ae49bc9e80597cb7667bdaa0877408a0ce66b92dcc85852fe247c2fa3ba57ebd",
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--a2-root", type=Path, required=True)
    args = parser.parse_args()
    root = args.a2_root.resolve()
    try:
        actual = {}
        for rel, expected in EXPECTED_SHA256.items():
            data = (root / rel).read_bytes()
            digest = hashlib.sha256(data).hexdigest()
            if expected and digest != expected:
                raise ValueError(f"A2 source hash mismatch: {rel}: {digest}")
            actual[rel] = digest
            print("A2_SOURCE_MATCH " + rel)

        header = (root / "include/kernel/arch.h").read_text(encoding="utf-8")
        asm = (root / "arch/riscv/context_switch.S").read_text(encoding="utf-8")
        timer = (root / "arch/riscv/timer.c").read_text(encoding="utf-8")
        irq_entry = (root / "arch/riscv/kernel_irq_entry.S").read_text(encoding="utf-8")
        timer_tick_test = (root / "tests/timer_proc_tick_test.c").read_text(encoding="utf-8")
        aspace_source = (root / "mm/aspace.c").read_text(encoding="utf-8")
        uaccess_header = (root / "include/kernel/uaccess.h").read_text(encoding="utf-8")
        uaccess_source = (root / "mm/uaccess.c").read_text(encoding="utf-8")
        proc_return = (root / "arch/riscv/proc_return.c").read_text(encoding="utf-8")
        required = (
            r"void\s+arch_context_switch\s*\(\s*struct\s+context\s*\*\s*old\s*,\s*const\s+struct\s+context\s*\*\s*next\s*\)\s*;",
            r"void\s+arch_timer_init\s*\(\s*uint64_t\s+interval_ticks\s*\)\s*;",
            r"void\s+arch_timer_rearm\s*\(\s*void\s*\)\s*;",
            r"void\s+arch_timer_stop\s*\(\s*void\s*\)\s*;",
        )
        if not all(re.search(pattern, header, re.S) for pattern in required):
            raise ValueError("A2 arch.h lacks the required context/timer API")
        if not re.search(r"^\s*arch_context_switch\s*:", asm, re.M):
            raise ValueError("A2 context_switch.S lacks arch_context_switch")
        if not re.search(r"^\s*arch_kernel_irq_entry\s*:", irq_entry, re.M):
            raise ValueError("A2 kernel_irq_entry.S lacks the kernel IRQ entry")
        if not all(name in timer for name in ("arch_timer_init", "arch_timer_rearm", "arch_timer_stop")):
            raise ValueError("A2 timer implementation is incomplete")
        dispatch = re.search(
            r"void\s+arch_kernel_irq_dispatch\s*\([^)]*\)\s*\{(.*?)\n\}",
            timer_tick_test, re.S)
        tick_callback = re.search(
            r"static\s+void\s+test_tick\s*\(\s*void\s*\)\s*\{(.*?)\n\}",
            timer_tick_test, re.S)
        if (dispatch is None or tick_callback is None or
                dispatch.group(1).find("arch_timer_rearm();") < 0 or
                dispatch.group(1).find("test_tick();") < 0 or
                dispatch.group(1).find("arch_timer_rearm();") >
                dispatch.group(1).find("test_tick();") or
                "proc_tick(false);" not in tick_callback.group(1)):
            raise ValueError("A2 timer test no longer proves rearm-before-real-proc_tick source order")
        if not re.search(r"int\s+as_clone\s*\(\s*struct\s+aspace\s*\*\s*src\s*,\s*struct\s+aspace\s*\*\s*\*\s*out\s*\)", aspace_source):
            raise ValueError("A2 aspace.c lacks the real as_clone implementation")
        if not re.search(r"int\s+copyout\s*\(\s*struct\s+aspace\s*\*\s*as\s*,\s*uint64_t\s+dst", uaccess_header) or "int copyout(" not in uaccess_source:
            raise ValueError("A2 user-access copyout API/implementation is missing")
        if not re.search(r"_Noreturn\s+void\s+arch_user_return\s*\(\s*struct\s+proc\s*\*\s*p\s*\)", proc_return):
            raise ValueError("A2 proc_return.c lacks arch_user_return")
        print("A2_AS_CLONE_SOURCE PASS")
        print("A2_COPYOUT_SOURCE PASS")
        print("A2_USER_RETURN_SOURCE PASS")
        print("A2_COMMIT " + A2_COMMIT)
        print("A2_CONTEXT_SWITCH_API PASS")
        print("A2_KERNEL_TIMER_API PASS")
        print("A2_KERNEL_IRQ_ENTRY PASS")
        print("A2_REAL_TIMER_PROC_TICK_TEST_SOURCE PASS")
        print("A2_DEPENDENCY_CHECK PASS")
        return 0
    except (OSError, UnicodeError, ValueError) as exc:
        print("A2_DEPENDENCY_ERROR: " + str(exc), file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
