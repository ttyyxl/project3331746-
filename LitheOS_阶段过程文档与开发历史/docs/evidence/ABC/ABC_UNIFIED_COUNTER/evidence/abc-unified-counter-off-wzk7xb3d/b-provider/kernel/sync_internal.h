#ifndef LITHEOS_KERNEL_SYNC_INTERNAL_H
#define LITHEOS_KERNEL_SYNC_INTERNAL_H

#include <kernel/sync.h>

/*
 * Sleep handoff primitive, private to B's process/synchronization code.
 * The caller must hold exactly two spinlocks: condition first, guard second.
 * It releases both without re-enabling SIE, leaving the hart scheduler-safe.
 * This is deliberately not part of the A/C public locking API.
 */
void spin_unlock_pair_for_sched(struct spinlock *condition,
                                struct spinlock *guard);

/* B-private nonblocking query; caller may have SIE disabled. */
bool spin_context_is_clear(void);

#endif
