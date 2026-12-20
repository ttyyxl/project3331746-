#ifndef LITHEOS_KERNEL_PROC_H
#define LITHEOS_KERNEL_PROC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <uapi/abi.h>
#include <kernel/sync.h>

#define NPROC 32
#define NOFILE 16
#define PROC_TIME_SLICE_TICKS 5U

/*
 * Process states.  V1 allows only:
 *   UNUSED -> EMBRYO -> RUNNABLE -> RUNNING
 *   RUNNING <-> SLEEPING
 *   RUNNING -> RUNNABLE
 *   RUNNING -> ZOMBIE -> UNUSED
 * EMBRYO is never scheduled.  A failed creation returns to UNUSED.
 * ZOMBIE keeps pid/parent/exit_status until proc_wait reaps it.
 * B01 defines the numeric mapping below for procinfo_v1.state.  The contract
 * specifies the state set/transitions, not these numbers.  A/C must reuse
 * this enum rather than define another mapping.
 */
enum proc_state {
    UNUSED = 0,
    EMBRYO = 1,
    RUNNABLE = 2,
    RUNNING = 3,
    SLEEPING = 4,
    ZOMBIE = 5,
};

/*
 * Shared trapframe/context layout.  B defines the C layout; A writes the
 * assembly offsets and static assertions.  Do not pack or change field order.
 */
struct trapframe {
    uint64_t kernel_satp, kernel_sp, kernel_trap, kernel_hartid;
    uint64_t epc;
    uint64_t ra, sp, gp, tp;
    uint64_t t0, t1, t2, s0, s1;
    uint64_t a0, a1, a2, a3, a4, a5, a6, a7;
    uint64_t s2, s3, s4, s5, s6, s7, s8, s9, s10, s11;
    uint64_t t3, t4, t5, t6;
};

struct context {
    uint64_t ra, sp, s0, s1, s2, s3, s4, s5;
    uint64_t s6, s7, s8, s9, s10, s11;
};

_Static_assert(sizeof(struct trapframe) == 288, "trapframe must be 288 bytes");
_Static_assert(_Alignof(struct trapframe) == 8, "trapframe must be 8-byte aligned");
_Static_assert(offsetof(struct trapframe, epc) == 32, "trapframe.epc offset must be 32");
_Static_assert(offsetof(struct trapframe, a0) == 112, "trapframe.a0 offset must be 112");

/* Every assembly-consumed slot is checked against the shared V1 layout. */
_Static_assert(offsetof(struct trapframe, kernel_satp) == 0, "trapframe.kernel_satp offset");
_Static_assert(offsetof(struct trapframe, kernel_sp) == 8, "trapframe.kernel_sp offset");
_Static_assert(offsetof(struct trapframe, kernel_trap) == 16, "trapframe.kernel_trap offset");
_Static_assert(offsetof(struct trapframe, kernel_hartid) == 24, "trapframe.kernel_hartid offset");
_Static_assert(offsetof(struct trapframe, ra) == 40, "trapframe.ra offset");
_Static_assert(offsetof(struct trapframe, sp) == 48, "trapframe.sp offset");
_Static_assert(offsetof(struct trapframe, gp) == 56, "trapframe.gp offset");
_Static_assert(offsetof(struct trapframe, tp) == 64, "trapframe.tp offset");
_Static_assert(offsetof(struct trapframe, t0) == 72, "trapframe.t0 offset");
_Static_assert(offsetof(struct trapframe, t1) == 80, "trapframe.t1 offset");
_Static_assert(offsetof(struct trapframe, t2) == 88, "trapframe.t2 offset");
_Static_assert(offsetof(struct trapframe, s0) == 96, "trapframe.s0 offset");
_Static_assert(offsetof(struct trapframe, s1) == 104, "trapframe.s1 offset");
_Static_assert(offsetof(struct trapframe, a1) == 120, "trapframe.a1 offset");
_Static_assert(offsetof(struct trapframe, a2) == 128, "trapframe.a2 offset");
_Static_assert(offsetof(struct trapframe, a3) == 136, "trapframe.a3 offset");
_Static_assert(offsetof(struct trapframe, a4) == 144, "trapframe.a4 offset");
_Static_assert(offsetof(struct trapframe, a5) == 152, "trapframe.a5 offset");
_Static_assert(offsetof(struct trapframe, a6) == 160, "trapframe.a6 offset");
_Static_assert(offsetof(struct trapframe, a7) == 168, "trapframe.a7 offset");
_Static_assert(offsetof(struct trapframe, s2) == 176, "trapframe.s2 offset");
_Static_assert(offsetof(struct trapframe, s3) == 184, "trapframe.s3 offset");
_Static_assert(offsetof(struct trapframe, s4) == 192, "trapframe.s4 offset");
_Static_assert(offsetof(struct trapframe, s5) == 200, "trapframe.s5 offset");
_Static_assert(offsetof(struct trapframe, s6) == 208, "trapframe.s6 offset");
_Static_assert(offsetof(struct trapframe, s7) == 216, "trapframe.s7 offset");
_Static_assert(offsetof(struct trapframe, s8) == 224, "trapframe.s8 offset");
_Static_assert(offsetof(struct trapframe, s9) == 232, "trapframe.s9 offset");
_Static_assert(offsetof(struct trapframe, s10) == 240, "trapframe.s10 offset");
_Static_assert(offsetof(struct trapframe, s11) == 248, "trapframe.s11 offset");
_Static_assert(offsetof(struct trapframe, t3) == 256, "trapframe.t3 offset");
_Static_assert(offsetof(struct trapframe, t4) == 264, "trapframe.t4 offset");
_Static_assert(offsetof(struct trapframe, t5) == 272, "trapframe.t5 offset");
_Static_assert(offsetof(struct trapframe, t6) == 280, "trapframe.t6 offset");

_Static_assert(sizeof(struct context) == 112, "context must be 112 bytes");
_Static_assert(_Alignof(struct context) == 8, "context must be 8-byte aligned");
_Static_assert(offsetof(struct context, ra) == 0, "context.ra offset");
_Static_assert(offsetof(struct context, sp) == 8, "context.sp offset");
_Static_assert(offsetof(struct context, s0) == 16, "context.s0 offset");
_Static_assert(offsetof(struct context, s1) == 24, "context.s1 offset");
_Static_assert(offsetof(struct context, s2) == 32, "context.s2 offset");
_Static_assert(offsetof(struct context, s3) == 40, "context.s3 offset");
_Static_assert(offsetof(struct context, s4) == 48, "context.s4 offset");
_Static_assert(offsetof(struct context, s5) == 56, "context.s5 offset");
_Static_assert(offsetof(struct context, s6) == 64, "context.s6 offset");
_Static_assert(offsetof(struct context, s7) == 72, "context.s7 offset");
_Static_assert(offsetof(struct context, s8) == 80, "context.s8 offset");
_Static_assert(offsetof(struct context, s9) == 88, "context.s9 offset");
_Static_assert(offsetof(struct context, s10) == 96, "context.s10 offset");
_Static_assert(offsetof(struct context, s11) == 104, "context.s11 offset");

struct aspace;
struct file;
struct inode;

/*
 * Complete PCB definition belongs to B.  A/C must use the accessors below
 * instead of reading fields by offset.
 */
struct proc {
    pid_t pid;
    enum proc_state state;
    struct proc *parent;
    int32_t exit_status;
    struct aspace *aspace;
    struct trapframe *trapframe;
    struct context context;
    void *kstack;
    struct inode *cwd;
    struct file *fds[NOFILE];
    uint16_t fd_reserved; /* B-owned unpublished FD slots, protected by fd_lock */
    uint64_t user_ticks;
    uint64_t context_switches;
    uint64_t user_bytes;
    char name[16];
};

void proc_init(void);   /* boot-time: mark all slots UNUSED, current=NULL */

/* Process accessors and lifecycle entry points are implemented on the
 * production phase3 path. B-private scheduler transitions and construction
 * helpers remain in proc_internal.h. Accessors return borrowed pointers;
 * ownership stays with the process or A-owned address-space implementation.
 * A/C use these accessors instead of depending on struct proc field offsets.
 */
struct proc *proc_current(void);
/*
 * Publish a fully constructed EMBRYO to the FIFO ready queue.
 * The caller must first bind a valid aspace/trapframe pair and prepare the
 * frozen context with B's proc_prepare_first_run() helper: context.ra points
 * to the B-owned first-run trampoline and context.sp is the 16-byte aligned
 * one-past-end stack top. Success changes only
 * EMBRYO -> RUNNABLE and enqueues atomically under the process-table lock.
 * It does not select the process, set proc_current(), or switch contexts.
 */
int proc_publish_runnable(struct proc *p);
struct aspace *proc_aspace(struct proc *p);
struct trapframe *proc_trapframe(struct proc *p);
/*
 * v0.1 construction-only binding.  p must be an exclusively owned EMBRYO
 * with a valid kernel stack and no existing address space.  On success,
 * ownership of as transfers to p; the trapframe is borrowed from A's
 * as_trapframe(as) accessor and must never be freed separately.  On failure,
 * the caller retains ownership of as and must call as_destroy(as).
 *
 * Unbind is only valid for an inactive EMBRYO.  It clears the matched pair
 * and destroys the owned address space outside the process-table lock.
 * This is rollback for construction, not the later exec/exit replacement path.
 */
int proc_bind_aspace(struct proc *p, struct aspace *as);
int proc_unbind_aspace(struct proc *p);
/*
 * Atomically replace the current RUNNING process's address-space/trapframe
 * pair.  On success, ownership of next transfers to the process and the old
 * address space is returned through old_out for destruction by the caller
 * after the table lock is released.  On failure, next remains caller-owned
 * and the process binding is unchanged.  This does not destroy either space;
 * the caller must wait until the old user page table is inactive before
 * destroying old_out (the normal U-trap path has already switched to kernel
 * satp before entering the syscall dispatcher).
 */
int proc_exec_commit(struct aspace *next, struct aspace **old_out);
/* One-past-end of the owned 4096-byte kernel stack, 16-byte aligned.
 * Returns 0 for NULL, foreign/UNUSED slots or unavailable/invalid stacks.
 * Borrowed address: caller must keep the process and its stack alive.
 * No guard page is provided. A must reject 0 before using it as SP. */
uint64_t proc_kstack_top(struct proc *p);
pid_t proc_pid(struct proc *p);
int proc_fork(void);
int proc_wait(uint64_t user_status); /* user address; 0 means no status output */
_Noreturn void proc_exit(int32_t status);
_Noreturn void proc_fault(int32_t reason);
/*
 * Enter B's single-hart scheduler after proc_init(). This is a non-returning
 * boot handoff; it starts the oldest RUNNABLE process and waits for interrupts
 * when the ready queue is empty. Idle uses the scheduler context (no idle PCB)
 * and requires A to enable the relevant local interrupt source before the
 * scheduler can be woken. B provides deferred user-tick preemption; A must
 * invoke proc_user_timer_return once per acknowledged user timer trap.
 */
_Noreturn void proc_scheduler_start(void);
void proc_yield(void);
/*
 * Called once per acknowledged timer event. from_user is true only when the
 * interrupted context was U-mode and its complete trapframe has been saved.
 * Timer accounting never switches contexts directly.
 */
void proc_tick(bool from_user);
/* A calls this once after saving the complete U frame and rearming the
 * timer, at the lock-free return boundary. Pass trap-entry sstatus.
 * Replaces (never supplements) a direct proc_tick(true) for that event.
 * A owns SPIE, stvec, satp and sret. Returns on the same process stack. */
void proc_user_timer_return(struct trapframe *tf, uint64_t entry_status);
/* Lower-level consumer for split accounting/return paths. */
void proc_preempt_if_needed(void);
/* Sleep for the requested number of proc_tick() events. Periodic hardware
 * timer delivery is integrated separately. */
int proc_sleep_ticks(uint64_t ticks);
/* Caller holds only held, with SIE already disabled; returns holding held. */
void proc_sleep(void *chan, struct spinlock *held);
/* Wake every SLEEPING process registered on chan; caller protects condition. */
void proc_wakeup(void *chan);
size_t proc_snapshot(struct procinfo_v1 *dst, size_t cap);

#endif /* LITHEOS_KERNEL_PROC_H */
