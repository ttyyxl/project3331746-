#include <stddef.h>
#include <stdint.h>

#include <kernel/arch.h>
#include <kernel/panic.h>
#include <kernel/sync.h>
#include <kernel/proc.h>

#include "sync_internal.h"

/* V1: one hart, no scheduling while holding a spinlock.  This private state
 * is not a multi-hart implementation and does not change the public layout. */
static uint32_t irq_depth;
static uint64_t outer_irq_flags;

_Static_assert(__atomic_always_lock_free(sizeof(int), 0),
               "spinlock requires native lock-free int atomics");

static void irq_push(void)
{
    uint64_t flags = arch_irq_save();

    if (irq_depth == UINT32_MAX)
        panic("spin: IRQ nesting overflow");
    if (irq_depth != 0 && (flags & ARCH_SSTATUS_SIE) != 0)
        panic("spin: SIE enabled inside critical section");
    if (irq_depth == 0)
        outer_irq_flags = flags;
    irq_depth++;
}

static void irq_pop(void)
{
    uint64_t flags = arch_irq_save();

    if ((flags & ARCH_SSTATUS_SIE) != 0)
        panic("spin: unlock with SIE enabled");
    if (irq_depth == 0)
        panic("spin: IRQ nesting underflow");
    irq_depth--;
    if (irq_depth == 0)
        arch_irq_restore(outer_irq_flags);
}

void spin_init(struct spinlock *lk, const char *name)
{
    if (lk == NULL)
        panic("spin_init: null lock");
    /* Only initialize unpublished/inactive locks, never a held lock. */
    lk->name = name;
    __atomic_store_n(&lk->locked, 0, __ATOMIC_RELAXED);
}

bool spin_holding(struct spinlock *lk)
{
    if (lk == NULL)
        panic("spin_holding: null lock");

    uint64_t flags = arch_irq_save();
    if (irq_depth != 0 && (flags & ARCH_SSTATUS_SIE) != 0)
        panic("spin_holding: SIE enabled while locked");
    /* With one hart and no locked scheduling, any legitimately held lock
     * belongs to this hart.  Do not invent a hart-id/owner ABI. */
    bool held = irq_depth != 0 &&
                __atomic_load_n(&lk->locked, __ATOMIC_ACQUIRE) != 0;
    arch_irq_restore(flags);
    return held;
}

bool spin_context_is_clear(void)
{
    uint64_t flags = arch_irq_save();
    bool clear = irq_depth == 0;
    arch_irq_restore(flags);
    return clear;
}

void spin_assert_schedulable(void)
{
    uint64_t flags = arch_irq_save();

    if ((flags & ARCH_SSTATUS_SIE) != 0)
        panic("scheduler: SIE must be disabled");
    if (irq_depth != 0)
        panic("scheduler: spinlock nesting must be zero");

    /* flags has SIE clear, so restoring it preserves the disabled state. */
    arch_irq_restore(flags);
}

void spin_lock(struct spinlock *lk)
{
    if (lk == NULL)
        panic("spin_lock: null lock");

    irq_push();
    if (__atomic_load_n(&lk->locked, __ATOMIC_RELAXED) != 0)
        panic("spin_lock: recursive lock");
    while (__atomic_exchange_n(&lk->locked, 1, __ATOMIC_ACQUIRE) != 0) {
        /* V1 legitimate contention is excluded by the single-hart rule. */
    }
}

void spin_unlock(struct spinlock *lk)
{
    if (lk == NULL)
        panic("spin_unlock: null lock");
    uint64_t flags = arch_irq_save();
    if ((flags & ARCH_SSTATUS_SIE) != 0 && irq_depth != 0)
        panic("spin_unlock: SIE enabled while locked");
    if (irq_depth == 0)
        panic("spin_unlock: IRQ nesting underflow/unheld lock");
    if (__atomic_load_n(&lk->locked, __ATOMIC_RELAXED) != 1)
        panic("spin_unlock: unheld lock");

    __atomic_store_n(&lk->locked, 0, __ATOMIC_RELEASE);
    irq_pop();
}

/*
 * Atomically drop the caller's condition lock and B's process-table guard.
 * proc_sleep acquires the guard while the condition lock is held, publishes
 * SLEEPING, then uses this primitive immediately before arch_context_switch.
 * Exactly two locks must be active and the scheduler's SIE=0 invariant must
 * already hold.  In particular, this must not restore the pre-lock SIE=1
 * state: a process is switched out only with interrupts disabled.
 */
void spin_unlock_pair_for_sched(struct spinlock *condition,
                                struct spinlock *guard)
{
    if (condition == NULL || guard == NULL || condition == guard)
        panic("spin_sched_unlock: invalid lock pair");

    uint64_t flags = arch_irq_save();
    if ((flags & ARCH_SSTATUS_SIE) != 0)
        panic("spin_sched_unlock: SIE enabled");
    if (irq_depth != 2)
        panic("spin_sched_unlock: expected exactly two nested locks");
    if ((outer_irq_flags & ARCH_SSTATUS_SIE) != 0)
        panic("spin_sched_unlock: caller entered with SIE enabled");
    if (__atomic_load_n(&condition->locked, __ATOMIC_RELAXED) != 1 ||
        __atomic_load_n(&guard->locked, __ATOMIC_RELAXED) != 1)
        panic("spin_sched_unlock: lock pair not held");

    __atomic_store_n(&condition->locked, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&guard->locked, 0, __ATOMIC_RELEASE);
    irq_depth = 0;
    outer_irq_flags = 0;
    /* Deliberately leave SIE disabled across the context switch. */
}

/* Single-hart runtime I/O may sleep only outside spin critical sections. */
bool spin_can_sleep(void)
{
    uint64_t flags = arch_irq_save();
    bool result = irq_depth == 0;
    arch_irq_restore(flags);
    return result;
}
