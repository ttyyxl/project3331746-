#ifndef LITHEOS_KERNEL_SYNC_H
#define LITHEOS_KERNEL_SYNC_H

#include <stdbool.h>
#include <stdint.h>

/*
 * B implements the frozen V1 object layouts without adding owner fields.
 * kernel/sync.c provides the spin operations; kernel/mutex.c provides the
 * sleeping mutex operations using proc_sleep/proc_wakeup. Target integration
 * still requires the reviewed A IRQ/context-switch dependencies.
 *
 * Required implementation semantics (no implementation lives in this header):
 * - spin_lock uses nested interrupt-disable counting; the final unlock
 *   restores the interrupt state from before the outermost acquisition.
 * - A's IRQ implementation was reviewed at cbc45c5; its declarations belong
 *   in A's arch.h.  B does not provide a second CSR/IRQ implementation.
 * - volatile fields are not atomic operations or a mutual-exclusion proof.
 * - Under a spinlock: no disk I/O, file parsing, or ordinary scheduling.
 * - The sole scheduling exception is proc_sleep(chan, held): the caller
 *   holds the condition lock; sleep registers SLEEPING and releases held
 *   atomically with respect to wakeup, then reacquires held before returning.
 *   Callers recheck the condition in a while loop; wakeup is not a guarantee
 *   that the condition is true.  Keep the channel alive while waiters exist.
 * - A mutex is a sleeping lock, not a spinlock alias. IRQ handlers must not
 *   acquire mutexes. Mutex objects must outlive all owners and waiters; only
 *   the logical owner may unlock. The frozen layout has no owner diagnostics.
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

/*
 * B-private scheduler precondition assertion.  The caller must already have
 * disabled S-mode interrupts; this checks that SIE is still clear and that
 * no spinlock nesting is active.  It does not change the caller's IRQ state.
 * A/C must not use this as a general locking or scheduling interface.
 */
void spin_assert_schedulable(void);
bool spin_can_sleep(void);

void mutex_init(struct mutex *m, const char *name);
void mutex_lock(struct mutex *m);
void mutex_unlock(struct mutex *m);

#endif /* LITHEOS_KERNEL_SYNC_H */
