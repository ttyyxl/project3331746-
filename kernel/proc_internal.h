#ifndef LITHEOS_PROC_INTERNAL_H
#define LITHEOS_PROC_INTERNAL_H

#include <stdint.h>

/* B-private construction helpers, not an A/C public interface or scheduler.
 * Successful reservation owns one A-allocated stack page, but no address
 * space/user context and cannot run. Caller exclusively owns its reservation.
 * Release accepts resource-free EMBRYO except for the owned kernel stack;
 * never call release while executing on that stack. */
struct proc;
int proc_reserve_slot(struct proc **out);
void proc_release_slot(struct proc *p);
uint64_t proc_uptime_ticks(void);

#endif
