#include <stdint.h>
#include <kernel/arch.h>
#include <kernel/mm.h>
#include <kernel/proc.h>
#include <kernel/panic.h>

/*
 * Caller must keep p, its aspace and kernel stack alive.
 * This wrapper does not schedule, publish RUNNING, or set proc_current.
 * Interrupt policy remains that of arch_enter_user.
 */
_Noreturn void arch_user_return(struct proc *p)
{
    (void)arch_irq_save();

    if (p == 0)
        panic("arch_user_return: null process");

    uint64_t top = proc_kstack_top(p);
    if (top == 0 || (top & 15) != 0)
        panic("arch_user_return: invalid kernel stack");

    struct aspace *as = proc_aspace(p);
    struct trapframe *tf = proc_trapframe(p);

    if (as == 0 || tf == 0 || as_trapframe(as) != tf)
        panic("arch_user_return: invalid address-space binding");

    arch_enter_user(tf, as_satp(as), top, 0);
}
