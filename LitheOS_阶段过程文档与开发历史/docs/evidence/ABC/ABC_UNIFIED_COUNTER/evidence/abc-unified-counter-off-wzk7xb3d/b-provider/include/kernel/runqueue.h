#ifndef LITHEOS_KERNEL_RUNQUEUE_H
#define LITHEOS_KERNEL_RUNQUEUE_H

/*
 * B-owned FIFO ready queue for the V1 single-hart round-robin scheduler.
 *
 * This module only manages ready-queue membership and selection order. It
 * does not perform a context switch, change proc state, manipulate IRQ state,
 * or make a process runnable. The scheduler caller must serialize every
 * operation and the associated proc-state transition with its scheduler
 * lock. A process must be removed from the queue before leaving RUNNABLE.
 *
 * On dispatch, pop the oldest RUNNABLE process and change it to RUNNING while
 * still holding the scheduler lock. On yield/quantum expiry, change the
 * current process RUNNING -> RUNNABLE and append it to the tail under that
 * same lock. This provides FIFO round-robin order without depending on A's
 * architecture context-switch implementation.
 */

#include <stdbool.h>
#include <stddef.h>

#include <kernel/proc.h>

struct runqueue_entry {
    struct proc *proc;
    pid_t pid_snapshot;
};

struct runqueue {
    struct runqueue_entry entries[NPROC];
    size_t head;
    size_t count;
};

/* Initialize an inactive queue. Returns -EINVAL for a NULL queue. */
int runqueue_init(struct runqueue *rq);

/*
 * Append a RUNNABLE process to the tail.
 * Returns -EINVAL for invalid arguments/process state, -EEXIST if the
 * process (or its PID) is already queued, -EAGAIN if the queue is full,
 * and -ECORRUPT if an existing queue invariant is broken.
 */
int runqueue_push(struct runqueue *rq, struct proc *p);

/*
 * Remove the oldest RUNNABLE process.
 * Returns -EINVAL for invalid arguments, -EAGAIN if empty, and -ECORRUPT
 * if queue membership/state invariants are broken. On failure, *out is NULL.
 * The caller, not this function, changes the returned process to RUNNING.
 */
int runqueue_pop(struct runqueue *rq, struct proc **out);

/* Remove a specific queued process; absent processes return -ENOENT. */
int runqueue_remove(struct runqueue *rq, struct proc *p);

/* Validated query helpers. */
int runqueue_count(const struct runqueue *rq, size_t *out);
int runqueue_contains(const struct runqueue *rq, const struct proc *p,
                      bool *out);

/* Full invariant check; returns 0, -EINVAL, or -ECORRUPT. */
int runqueue_validate(const struct runqueue *rq);

#endif /* LITHEOS_KERNEL_RUNQUEUE_H */
