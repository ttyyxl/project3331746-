#ifndef LITHEOS_PROC_INTERNAL_H
#define LITHEOS_PROC_INTERNAL_H

#include <stddef.h>
#include <stdint.h>
#ifdef BC03_RV64_TEST
#include <stdbool.h>
#endif
#include <uapi/abi.h>

/* B-private construction helpers, not an A/C public interface.
 * Successful reservation owns one A-allocated stack page but is still EMBRYO.
 * The caller exclusively owns construction until proc_publish_runnable().
 * Release accepts a resource-free EMBRYO except for its owned kernel stack;
 * never call release while executing on that stack. */
struct proc;
struct proc *proc_lookup_pid(pid_t pid); /* B-private diagnostic/test accessor. */
typedef void (*proc_first_entry_fn)(struct proc *p);
int proc_reserve_slot(struct proc **out);
void proc_release_slot(struct proc *p);
#ifdef B_C_FS
/* Attach one owned reference to C's permanent root inode before publication. */
int proc_init_cwd(struct proc *p);
/* Drop all C-owned cwd/FD references from an unpublished EMBRYO, outside locks. */
void proc_drop_c_resources(struct proc *p);
#endif
#ifdef BC03_RV64_TEST
/* Test-only hooks linked exclusively by MODE=bc-fs-lifecycle-rv64. */
void bc03_rv64_prepare_init(struct proc *p);
void bc03_rv64_after_fork(struct proc *parent, struct proc *child);
void bc03_rv64_after_reap(pid_t pid, bool orphan_reclaimed);
void bc03_rv64_after_wait(pid_t pid, int32_t status);
#endif
/* Construction rollback only: valid before the process has ever dispatched. */
int proc_unpublish_runnable(struct proc *p);
/* B-internal scheduler diagnostics; callers receive validated snapshots. */
int proc_ready_count(size_t *out);
int proc_ready_validate(void);
uint64_t proc_uptime_ticks(void);

/*
 * Initialize the frozen context layout for a newly constructed user process.
 * Requires an exclusively owned EMBRYO with a bound address space/trapframe.
 * Sets ra to B's non-returning first-run wrapper and sp to the owned stack top.
 */
int proc_prepare_first_run(struct proc *p, proc_first_entry_fn entry);

/*
 * Scheduler state transitions.  Both require SIE already disabled and zero
 * spinlock nesting; they return with SIE still disabled and no lock held.
 * relinquish: RUNNING/current -> RUNNABLE/ready-queue, current becomes NULL.
 * dispatch: oldest RUNNABLE -> RUNNING/current.  Returns -EAGAIN if empty.
 * The caller must not enable interrupts or enter another scheduling path
 * between these transitions and the corresponding architecture switch.
 */
int proc_schedule_relinquish(struct proc **old_out);
int proc_schedule_dispatch(struct proc **next_out);
/* Scheduler-context-only empty-queue wait; requires SIE off and no locks. */
void proc_scheduler_idle_wait(void);
/* Scheduler-context-only deferred teardown; exposed for B Host protocol tests. */
void proc_scheduler_reap_exited(void);

/* Exposed only to B tests for validating the prepared first-run target. */
uintptr_t proc_first_run_entry_address(void);

#endif
