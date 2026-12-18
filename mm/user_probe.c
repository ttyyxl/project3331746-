#include <stddef.h>
#include <stdint.h>
#include <kernel/arch.h>
#include <kernel/panic.h>
#include <kernel/uart.h>
#include "aspace_internal.h"

extern char trampoline_start[], trampoline_user_entry[];
extern char trampoline_user_return[];
extern char user_probe_start[], user_probe_end[];
extern void arch_user_trap_entry(void);

static struct aspace *probe_as;
static void *probe_kernel_stack;
static unsigned returns_seen;
#ifdef TEST_USER_TIMER
static uint64_t last_user_progress;
#endif


#ifdef TEST_USER_REGS
static void set_probe_registers(struct trapframe *tf, uint64_t base)
{
    tf->ra = base + 1;
    tf->sp = base + 2;
    tf->gp = base + 3;
    tf->tp = base + 4;
    tf->t0 = base + 5;
    tf->t1 = base + 6;
    tf->t2 = base + 7;
    tf->s0 = base + 8;
    tf->s1 = base + 9;
    tf->a0 = base + 10;
    tf->a1 = base + 11;
    tf->a2 = base + 12;
    tf->a3 = base + 13;
    tf->a4 = base + 14;
    tf->a5 = base + 15;
    tf->a6 = base + 16;
    tf->a7 = base + 17;
    tf->s2 = base + 18;
    tf->s3 = base + 19;
    tf->s4 = base + 20;
    tf->s5 = base + 21;
    tf->s6 = base + 22;
    tf->s7 = base + 23;
    tf->s8 = base + 24;
    tf->s9 = base + 25;
    tf->s10 = base + 26;
    tf->s11 = base + 27;
    tf->t3 = base + 28;
    tf->t4 = base + 29;
    tf->t5 = base + 30;
    tf->t6 = base + 31;
}

static void check_probe_registers(struct trapframe *tf, uint64_t base)
{
    if (tf->ra != base + 1)
        panic("user register mismatch: ra");
    if (tf->sp != base + 2)
        panic("user register mismatch: sp");
    if (tf->gp != base + 3)
        panic("user register mismatch: gp");
    if (tf->tp != base + 4)
        panic("user register mismatch: tp");
    if (tf->t0 != base + 5)
        panic("user register mismatch: t0");
    if (tf->t1 != base + 6)
        panic("user register mismatch: t1");
    if (tf->t2 != base + 7)
        panic("user register mismatch: t2");
    if (tf->s0 != base + 8)
        panic("user register mismatch: s0");
    if (tf->s1 != base + 9)
        panic("user register mismatch: s1");
    if (tf->a0 != base + 10)
        panic("user register mismatch: a0");
    if (tf->a1 != base + 11)
        panic("user register mismatch: a1");
    if (tf->a2 != base + 12)
        panic("user register mismatch: a2");
    if (tf->a3 != base + 13)
        panic("user register mismatch: a3");
    if (tf->a4 != base + 14)
        panic("user register mismatch: a4");
    if (tf->a5 != base + 15)
        panic("user register mismatch: a5");
    if (tf->a6 != base + 16)
        panic("user register mismatch: a6");
    if (tf->a7 != base + 17)
        panic("user register mismatch: a7");
    if (tf->s2 != base + 18)
        panic("user register mismatch: s2");
    if (tf->s3 != base + 19)
        panic("user register mismatch: s3");
    if (tf->s4 != base + 20)
        panic("user register mismatch: s4");
    if (tf->s5 != base + 21)
        panic("user register mismatch: s5");
    if (tf->s6 != base + 22)
        panic("user register mismatch: s6");
    if (tf->s7 != base + 23)
        panic("user register mismatch: s7");
    if (tf->s8 != base + 24)
        panic("user register mismatch: s8");
    if (tf->s9 != base + 25)
        panic("user register mismatch: s9");
    if (tf->s10 != base + 26)
        panic("user register mismatch: s10");
    if (tf->s11 != base + 27)
        panic("user register mismatch: s11");
    if (tf->t3 != base + 28)
        panic("user register mismatch: t3");
    if (tf->t4 != base + 29)
        panic("user register mismatch: t4");
    if (tf->t5 != base + 30)
        panic("user register mismatch: t5");
    if (tf->t6 != base + 31)
        panic("user register mismatch: t6");
}
#endif

static _Noreturn void resume_user(void)
{
    arch_enter_user(
        probe_as->trapframe,
        as_satp(probe_as),
        (uintptr_t)probe_kernel_stack + PAGE_SIZE,
        0
    );
}

_Noreturn void arch_user_trap_handler(uint64_t cause, uint64_t epc,
                                     uint64_t tval, uint64_t status)
{
    (void)tval;
    struct trapframe *tf = probe_as->trapframe;


#if defined(TEST_USER_KERNEL_READ) || defined(TEST_USER_TRAPFRAME_READ)
#ifdef TEST_USER_KERNEL_READ
    const uint64_t forbidden = 0x80200000UL;
#else
    const uint64_t forbidden = AS_TRAPFRAME;
#endif
    if (cause != 13 || (status & (1UL << 8)) != 0 ||
        tval != forbidden || epc < 0x1000 || epc >= 0x2000 ||
        tf->epc != epc)
        panic("user isolation test unexpected trap");

#ifdef TEST_USER_KERNEL_READ
    uart_puts("U-mode kernel read blocked: OK\n");
#else
    uart_puts("U-mode trapframe read blocked: OK\n");
#endif
    for (;;) {
        __asm__ volatile("wfi");
    }
#endif


#ifdef TEST_USER_REGS
    if (cause != 8 || (status & (1UL << 8)) != 0 ||
        epc != (returns_seen == 0 ? 0x1000UL : 0x1004UL) ||
        tf->epc != epc)
        panic("register test unexpected trap");

    check_probe_registers(tf, returns_seen == 0 ? 0x100UL : 0x200UL);

    if (returns_seen == 0) {
        uart_puts("All 31 user registers first round: OK\n");
        ++returns_seen;
        set_probe_registers(tf, 0x200);
        tf->epc += 4;
        resume_user();
    }

    uart_puts("All 31 user registers restore and save: OK\n");
    uart_puts("U-mode full register selftest: OK\n");
    for (;;) {
        __asm__ volatile("wfi");
    }
#endif


#ifdef TEST_USER_TIMER
    if (cause != ((1UL << 63) | 5) ||
        (status & (1UL << 8)) != 0 ||
        (epc != 0x1000 && epc != 0x1004) ||
        tf->epc != epc || tf->a1 != 0x1234 ||
        tf->sp != 0x40000000UL)
        panic("user timer unexpected trap or saved state");

    if (returns_seen != 0 && tf->s0 <= last_user_progress)
        panic("user made no progress between timer interrupts");

    last_user_progress = tf->s0;
    ++returns_seen;

    if (returns_seen == 3) {
        __asm__ volatile("csrw sie, zero" : : : "memory");
        arch_set_timer(UINT64_MAX);
        uart_puts("U-mode timer interrupts: 3 received\n");
        uart_puts("U-mode progress between timer interrupts: OK\n");
        uart_puts("U-mode timer roundtrip selftest: OK\n");
        for (;;) {
            __asm__ volatile("wfi");
        }
    }

    /*
     * Interrupts resume the interrupted instruction: do not add 4 to epc.
     * 100000 ticks = 10 ms at the host-verified 10 MHz timebase.
     */
    arch_set_timer(arch_time_read() + 100000UL);
    resume_user();
#endif

    /* scause=8 proves an environment call from U mode. */
    if (cause != 8 || (status & (1UL << 8)) != 0)
        panic("user probe did not trap from U mode");

    uint64_t expected_epc = returns_seen == 0 ? 0x1008 : 0x1010;
    if (epc != expected_epc || tf->epc != epc ||
        tf->a7 != 85 || tf->a1 != 0x1234 ||
        tf->sp != 0x40000000UL)
        panic("user probe saved context mismatch");

    if (returns_seen == 0) {
        if (tf->a0 != 42)
            panic("first user a0 mismatch");
        ++returns_seen;
        uart_puts("U-mode ecall and register save: OK\n");

        /* Test return-value restoration, then user addi increments it. */
        tf->a0 = 100;
        tf->epc += 4;
        resume_user();
    }

    if (tf->a0 != 101)
        panic("user register restore or resume failed");

    uart_puts("U-mode register restore and second trap: OK\n");
    uart_puts("U-mode roundtrip selftest: OK\n");

    /*
     * We are running on probe_kernel_stack. Do not free that stack here.
     * This isolated test intentionally stops with its resources retained.
     */
    for (;;) {
        __asm__ volatile("wfi");
    }
}

_Noreturn void user_roundtrip_selftest(void)
{
    if (as_create(&probe_as) != 0)
        panic("user probe aspace allocation failed");

    if (as_map_zero(probe_as, 0x1000, PAGE_SIZE,
                    U_READ | U_EXEC) != 0 ||
        as_map_zero(probe_as, 0x3fffc000UL, 4 * PAGE_SIZE,
                    U_READ | U_WRITE) != 0)
        panic("user probe mappings failed");

    uint64_t pa, permissions;
    if (pt_lookup(probe_as->root, 0x1000,
                  &pa, &permissions) != 0)
        panic("user probe code mapping missing");

    size_t length = (uintptr_t)user_probe_end -
                    (uintptr_t)user_probe_start;
    if (length > PAGE_SIZE)
        panic("user probe code too large");

    for (size_t i = 0; i < length; ++i)
        ((uint8_t *)(uintptr_t)pa)[i] =
            ((const uint8_t *)user_probe_start)[i];

    probe_kernel_stack = page_alloc();
    if (probe_kernel_stack == NULL)
        panic("user probe kernel stack allocation failed");

    struct trapframe *tf = probe_as->trapframe;
    __asm__ volatile("csrr %0, satp" : "=r"(tf->kernel_satp));
    tf->kernel_sp = (uintptr_t)probe_kernel_stack + PAGE_SIZE;
    tf->kernel_trap = (uintptr_t)arch_user_trap_entry;
    tf->kernel_hartid = 0;
    tf->epc = 0x1000;
    tf->sp = 0x40000000UL;
    tf->a1 = 0x1234;

    __asm__ volatile("fence.i" : : : "memory");
#ifdef TEST_USER_REGS
    set_probe_registers(tf, 0x100);
#endif
    uart_puts("TEST: entering U-mode roundtrip\n");
#ifdef TEST_USER_TIMER
    arch_set_timer(UINT64_MAX);
    __asm__ volatile("csrw sie, %0"
                     : : "r"(1UL << 5) : "memory");
    arch_set_timer(arch_time_read() + 100000UL);
#endif

    resume_user();
}
