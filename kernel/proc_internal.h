#ifndef LITHEOS_PROC_INTERNAL_H
#define LITHEOS_PROC_INTERNAL_H

#include <stddef.h>
#include <stdint.h>

/* B-private construction helpers, not an A/C public interface.
 * Successful reservation owns one A-allocated stack page but is still EMBRYO.
 * The caller exclusively owns construction until proc_publish_runnable().
 * Release accepts a resource-free EMBRYO except for its owned kernel stack;
 * never call release while executing on that stack. */
struct proc;
int proc_reserve_slot(struct proc **out);
void proc_release_slot(struct proc *p);
/* Construction rollback only: valid before the process has ever dispatched. */
int proc_unpublish_runnable(struct proc *p);
/* B-internal scheduler diagnostics; callers receive validated snapshots. */
int proc_ready_count(size_t *out);
int proc_ready_validate(void);
uint64_t proc_uptime_ticks(void);

#endif
