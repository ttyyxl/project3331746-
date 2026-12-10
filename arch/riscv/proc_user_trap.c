#include <stdint.h>
#include <kernel/arch.h>
#include <kernel/proc.h>
#include <kernel/syscall.h>
#include <kernel/panic.h>

_Noreturn void arch_kernel_fault(uint64_t, uint64_t, uint64_t, uint64_t);

void arch_proc_user_dispatch(struct trapframe *tf, uint64_t cause,
                             uint64_t epc, uint64_t tval, uint64_t status)
{
    uint64_t current;
    __asm__ volatile("csrr %0, sstatus" : "=r"(current));
    if ((current & ARCH_SSTATUS_SIE) || (status & (1UL << 8)) ||
        tf == 0 || tf->epc != epc)
        panic("invalid process user trap state");

    if (cause == 8) {
        if (epc > UINT64_MAX - 4)
            panic("user ecall epc overflow");
        tf->epc = epc + 4;
        syscall_dispatch(tf);
        /* The old tf may no longer exist after a successful exec. */
    } else if (cause == ((1UL << 63) | 5UL)) {
        arch_timer_rearm();
        proc_tick(true);
    } else if (!(cause & (1UL << 63)) && cause <= 31) {
        proc_fault((int32_t)cause);
    } else {
        /* Unsupported interrupts must not be mistaken for user faults. */
        arch_kernel_fault(cause, epc, tval, status);
    }

    __asm__ volatile("csrr %0, sstatus" : "=r"(current));
    if (current & ARCH_SSTATUS_SIE)
        panic("user trap callback returned with SIE enabled");
}
