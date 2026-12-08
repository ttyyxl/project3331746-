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
#ifdef TEST_USER_TIMER
    if ((kernel_satp >> 60) != 8 || sources != (1UL << 5))
        panic("timer return requires only STIE enabled");
#else
    if ((kernel_satp >> 60) != 8 || sources != 0)
        panic("user return requires kernel paging and IRQ sources off");
#endif

    /* Always replace trusted kernel fields before entering user mode. */
    tf->kernel_satp = kernel_satp;
    tf->kernel_sp = kernel_stack_top;
    tf->kernel_trap = (uintptr_t)arch_user_trap_entry;
    tf->kernel_hartid = hart_id;

    uint64_t vector = TRAMPOLINE_VA +
        ((uintptr_t)trampoline_user_entry -
         (uintptr_t)trampoline_start);
    uint64_t epc = tf->epc;
    uint64_t status = 0;
#ifdef TEST_USER_TIMER
    /* SRET enables SIE from SPIE; kernel execution remains IRQ-disabled. */
    status = 1UL << 5;
#endif


    /*
     * SPP=U; SIE/SPIE=0; SUM/MXR=0; FP/vector disabled.
     * Interrupt-enabled user return will be added with timer support.
     */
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
