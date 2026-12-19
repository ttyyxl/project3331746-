#include <stdint.h>
#include <kernel/arch.h>
#include <kernel/proc.h>
#include <kernel/panic.h>

#define TRAMPOLINE_VA 0x3ffffff000UL
#define TRAPFRAME_VA  0x3fffffe000UL

extern char trampoline_start[], trampoline_user_entry[];
extern char trampoline_user_return[];
extern void arch_user_trap_entry(void);

_Noreturn void arch_enter_user(struct trapframe *tf,
                              uint64_t user_satp,
                              uint64_t kernel_stack_top,
                              uint64_t hart_id)
{
    (void)arch_irq_save();

    if (tf == 0 || kernel_stack_top == 0 ||
        (kernel_stack_top & 15) != 0 || hart_id != 0 ||
        (user_satp >> 60) != 8)
        panic("invalid arch_enter_user arguments");

    uint64_t kernel_satp, sources;
    __asm__ volatile("csrr %0, satp" : "=r"(kernel_satp));
    __asm__ volatile("csrr %0, sie" : "=r"(sources));
    uint64_t expected_sources = 1UL << 5; /* STIE */
#ifdef CONFIG_UART_RX
    expected_sources |= 1UL << 9; /* SEIE */
#endif
    if ((kernel_satp >> 60) != 8 || sources != expected_sources)
        panic("user return requires Sv39 and configured IRQ sources");

    /* Always replace trusted kernel fields before entering user mode. */
    tf->kernel_satp = kernel_satp;
    tf->kernel_sp = kernel_stack_top;
    tf->kernel_trap = (uintptr_t)arch_user_trap_entry;
    tf->kernel_hartid = hart_id;

    uint64_t vector = TRAMPOLINE_VA +
        ((uintptr_t)trampoline_user_entry -
         (uintptr_t)trampoline_start);
    uint64_t epc = tf->epc;
    /* SPP=U, SIE clear until sret, SPIE set, SUM/MXR clear. */
    uint64_t status = 1UL << 5;
    __asm__ volatile(
        "csrw stvec, %0\n"
        "csrw sepc, %1\n"
        "csrw sstatus, %2"
        : : "r"(vector), "r"(epc), "r"(status) : "memory"
    );

    uintptr_t target = TRAMPOLINE_VA +
        ((uintptr_t)trampoline_user_return -
         (uintptr_t)trampoline_start);

    ((void (*)(uint64_t, uint64_t))target)(
        TRAPFRAME_VA, user_satp);

    __builtin_unreachable();
}

#include <kernel/mm.h>

_Noreturn void arch_user_return(struct proc *p)
{
    (void)arch_irq_save();

    if (!p || proc_current() != p || p->state != RUNNING)
        panic("arch_user_return: invalid current process");

    uint64_t top = proc_kstack_top(p);
    if (top == 0 || (top & 15) != 0)
        panic("arch_user_return: invalid kernel stack");

    struct aspace *as = proc_aspace(p);
    struct trapframe *tf = proc_trapframe(p);

    if (as == 0 || tf == 0 || as_trapframe(as) != tf)
        panic("arch_user_return: invalid address-space binding");

    arch_enter_user(tf, as_satp(as), top, 0);
}
