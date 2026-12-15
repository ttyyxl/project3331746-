#include <kernel/arch.h>
#include <kernel/mm.h>
#include <kernel/proc.h>
#include <kernel/syscall.h>
#include <kernel/panic.h>
#ifdef H2_BOOT
#include <kernel/init.h>
#endif

_Noreturn void arch_kernel_fault(uint64_t, uint64_t, uint64_t, uint64_t);
#ifdef H2_USER_PROBE
void h2_user_finish(void);
void h2_user_observe(struct proc *, uint64_t);
#endif

_Noreturn void arch_user_trap_handler(uint64_t cause, uint64_t epc,
                                      uint64_t tval, uint64_t status)
{
    if (arch_irq_save() || (status & ((1UL << 8) | ARCH_SSTATUS_SIE)))
        panic("bad U trap state");
    struct proc *p = proc_current();
    if (!p || p->state != RUNNING || !p->aspace)
        panic("no running user process");
    struct trapframe *tf = proc_trapframe(p);
    if (!tf || tf != as_trapframe(p->aspace) || tf->epc != epc)
        panic("invalid user trapframe");
    if (cause == 8) {
        if (epc > UINT64_MAX - 4)
            panic("ecall overflow");
        tf->epc = epc + 4;
#ifdef H2_BOOT
        init_boot_ecall(p, tf);
#endif
        syscall_dispatch(tf);
    } else if (cause == ((1UL << 63) | 5UL)) {
        arch_timer_rearm();
#ifdef H2_USER_PROBE
        h2_user_observe(p, epc);
#endif
        proc_user_timer_return(tf, status);
        if (proc_current() != p || proc_trapframe(p) != tf || tf->epc != epc)
            panic("wrong timer continuation");
#ifdef H2_USER_PROBE
        h2_user_finish();
#endif
    } else if (!(cause >> 63) && cause <= 31) {
        proc_fault((int32_t)cause);
    } else {
        arch_kernel_fault(cause, epc, tval, status);
    }
    if (arch_irq_save())
        panic("U trap callback enabled interrupts");
    arch_user_return(proc_current());
}
