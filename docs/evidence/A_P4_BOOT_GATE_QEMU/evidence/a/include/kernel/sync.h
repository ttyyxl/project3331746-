#ifndef LITHEOS_KERNEL_SYNC_H
#define LITHEOS_KERNEL_SYNC_H

#include <stdbool.h>
#include <stdint.h>

/*
 * B01 publishes V1 declarations (contract 6.2) and preserves B's existing
 * object layouts.  There is no kernel/sync.c implementation yet: including
 * this header does not make these functions available for linking/running.
 *
 * Required implementation semantics, not implemented by this header:
 * - spin_lock uses nested interrupt-disable counting; the final unlock
 *   restores the interrupt state from before the outermost acquisition.
 * - A's IRQ save/restore semantics are confirmed, but its implementation
 *   is not delivered.  The declarations belong in A's arch.h, not here.
 * - volatile fields are not atomic operations or a mutual-exclusion proof.
 * - Under a spinlock: no disk I/O, file parsing, or ordinary scheduling.
 * - The sole scheduling exception is proc_sleep(chan, held): the caller
 *   holds the condition lock; sleep registers SLEEPING and releases held
 *   atomically with respect to wakeup, then reacquires held before returning.
 *   Callers recheck the condition in a while loop; wakeup is not a guarantee
 *   that the condition is true.  Keep the channel alive while waiters exist.
 * - A mutex is a sleeping lock, not a spinlock alias.  IRQ handlers must not
 *   acquire mutexes.  Sleeping mutexes require the later sleep/wakeup work.
 * A/C must not call these interfaces until implementation/consumer validation.
 */

struct spinlock {
    volatile int locked;
    const char *name;
};

struct mutex {
    struct spinlock lk;
    volatile int locked;
    const char *name;
};

void spin_init(struct spinlock *lk, const char *name);
void spin_lock(struct spinlock *lk);
void spin_unlock(struct spinlock *lk);
bool spin_holding(struct spinlock *lk);

void mutex_init(struct mutex *m, const char *name);
void mutex_lock(struct mutex *m);
void mutex_unlock(struct mutex *m);

#endif /* LITHEOS_KERNEL_SYNC_H */
