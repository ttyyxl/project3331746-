#include <stdint.h>
#include <kernel/arch.h>
#include <kernel/proc.h>
#include <kernel/panic.h>

extern void arch_proc_kernel_entry(void);
_Noreturn void arch_kernel_fault(uint64_t, uint64_t, uint64_t, uint64_t);

void arch_proc_trap_init(void)
{
    (void)arch_irq_save();
    __asm__ volatile("csrw sie, zero" : : : "memory");
    __asm__ volatile("csrw stvec, %0"
                     : : "r"((uintptr_t)arch_proc_kernel_entry) : "memory");
}

void arch_proc_kernel_dispatch(uint64_t cause, uint64_t epc,
                               uint64_t tval, uint64_t status)
{
    uint64_t current;
    __asm__ volatile("csrr %0, sstatus" : "=r"(current));
    if (!(status & (1UL << 8)) || (current & ARCH_SSTATUS_SIE))
        panic("invalid process kernel trap state");

    if (cause == ((1UL << 63) | 5UL)) {
        /* A acknowledges/rearms before B observes the tick. */
        arch_timer_rearm();
        proc_tick(false);
        __asm__ volatile("csrr %0, sstatus" : "=r"(current));
        if (current & ARCH_SSTATUS_SIE)
            panic("proc_tick returned with SIE enabled");
        return;
    }
    arch_kernel_fault(cause, epc, tval, status);
}
