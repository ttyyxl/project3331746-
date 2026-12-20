#ifdef B_C_FS_MOUNT
#include <kernel/fd.h>
#endif
#include <kernel/proc.h>
#include <kernel/arch.h>
#include <kernel/panic.h>
#include <kernel/mm.h>
#include <kernel/uaccess.h>
#include <kernel/runqueue.h>
#include <uapi/errno.h>

#include "proc_internal.h"
#include "sync_internal.h"

/* A's production architecture layer exports these symbols.
 * They are link requirements, never B fallback implementations. */
extern void arch_context_switch(struct context *old, const struct context *next);
extern _Noreturn void arch_user_return(struct proc *p);

#if !defined(__riscv)
/* Host-only idle hook supplied by the scheduler protocol test support. */
extern void proc_host_idle_wait(void);
#endif

static struct proc proc_table[NPROC];
static struct proc *current_proc;
#ifdef B_PHASE3
/* A sleeping waiter cannot exit until it resumes. Reject a kernel caller
 * attempting to abandon protected state instead of unlocking it silently. */
static unsigned held_mutexes[NPROC];
void proc_mutex_account(struct proc *p, bool acquire)
{
    size_t i = (size_t)(p - proc_table);
    if (i >= NPROC || p != current_proc ||
        (!acquire && !held_mutexes[i]))
        panic("mutex accounting mismatch");
    if (acquire)
        ++held_mutexes[i];
    else
        --held_mutexes[i];
}
#endif
static struct context scheduler_context;
static bool scheduler_started;
static struct proc *exiting_proc;
static struct spinlock table_lock;
static struct spinlock wait_lock;
static struct runqueue ready_queue;
static void *sleep_channels[NPROC];
static uint64_t sleep_deadlines[NPROC];
static bool sleep_timed[NPROC];
static uint64_t slice_ticks[NPROC];
static bool resched_pending[NPROC];
static bool wait_reaping[NPROC];
static bool orphan_reap[NPROC];
static char timed_sleep_channel;
static char wait_channel;
static uint64_t next_pid;
static uint64_t boot_ticks;
static bool initialized;

/* B-private ownership records; never infer ownership from a caller's pointer.
 * busy prevents reuse/release while allocation, external validation, or
 * freeing runs outside table_lock. */
static struct {
    void *base;
    bool busy;
    proc_first_entry_fn first_entry;
    bool first_run_pending;
    bool ever_dispatched;
} stacks[NPROC];

_Static_assert(PAGE_SIZE == 4096 && PAGE_SIZE % 16 == 0,
               "v0.1 kernel stack requires one aligned 4096-byte page");

static size_t slot_index(struct proc *p)
{
    for (size_t i = 0; i < NPROC; i++)
        if (p == &proc_table[i])
            return i;
    return NPROC;
}

static void clear_slot(struct proc *p)
{
    /* Volatile byte writes avoid a freestanding libc memset dependency. */
    volatile unsigned char *raw = (volatile unsigned char *)p;
    for (size_t b = 0; b < sizeof(*p); b++)
        raw[b] = 0;
    p->state = UNUSED;
    p->pid = -1;
    size_t i = slot_index(p);
    sleep_channels[i] = NULL;
    sleep_deadlines[i] = 0;
    sleep_timed[i] = false;
    slice_ticks[i] = 0;
    resched_pending[i] = false;
    wait_reaping[i] = false;
    orphan_reap[i] = false;
}

static void require_initialized(void)
{
    if (!initialized)
        panic("proc: initialization required");
}

/*
 * Every new process starts through this B-owned trampoline.  Its callback is
 * supplied by the creator; Fork validates its binding before user return.
 * The callback must not return; a kernel-thread entry must explicitly call
 * proc_exit() when it has completed, rather than falling off this frame.
 */
static _Noreturn void proc_first_run_entry(void)
{
    struct proc *p;
    proc_first_entry_fn entry;

    spin_lock(&table_lock);
    p = current_proc;
    size_t i = slot_index(p);
    if (i == NPROC || p->state != RUNNING || stacks[i].busy ||
        stacks[i].first_entry == NULL || !stacks[i].first_run_pending ||
        p->aspace == NULL ||
        p->trapframe == NULL)
        panic("proc first-run: invalid current process");
    entry = stacks[i].first_entry;
    stacks[i].first_entry = NULL;
    stacks[i].first_run_pending = false;
    spin_unlock(&table_lock);

    entry(p);
    panic("proc first-run: entry callback returned");
}

uintptr_t proc_first_run_entry_address(void)
{
    return (uintptr_t)&proc_first_run_entry;
}

void proc_init(void)
{
    if (initialized)
        panic("proc_init: already initialized");
    spin_init(&table_lock, "proc table");
    spin_init(&wait_lock, "proc wait");
    if (runqueue_init(&ready_queue) != 0)
        panic("proc_init: ready queue initialization failed");
    for (size_t i = 0; i < NPROC; i++) {
        clear_slot(&proc_table[i]);
        sleep_channels[i] = NULL;
        sleep_deadlines[i] = 0;
        sleep_timed[i] = false;
        slice_ticks[i] = 0;
        resched_pending[i] = false;
        wait_reaping[i] = false;
        orphan_reap[i] = false;
        stacks[i].base = NULL;
        stacks[i].busy = false;
        stacks[i].first_entry = NULL;
        stacks[i].first_run_pending = false;
        stacks[i].ever_dispatched = false;
    }
    current_proc = NULL;
    scheduler_started = false;
    exiting_proc = NULL;
    volatile unsigned char *scheduler_raw =
        (volatile unsigned char *)&scheduler_context;
    for (size_t b = 0; b < sizeof(scheduler_context); b++)
        scheduler_raw[b] = 0;
    next_pid = 1;
    boot_ticks = 0;
    initialized = true;
}

int proc_reserve_slot(struct proc **out)
{
    require_initialized();
    if (out == NULL)
        return -EINVAL;
    *out = NULL;
    spin_lock(&table_lock);
    for (size_t i = 0; i < NPROC; i++) {
        if (proc_table[i].state != UNUSED)
            continue;
        if (next_pid > INT32_MAX) {
            spin_unlock(&table_lock);
            return -EOVERFLOW;
        }
        proc_table[i].pid = (pid_t)next_pid++;
        proc_table[i].state = EMBRYO;
        stacks[i].busy = true;
        stacks[i].first_entry = NULL;
        stacks[i].first_run_pending = false;
        stacks[i].ever_dispatched = false;
        slice_ticks[i] = 0;
        resched_pending[i] = false;
        wait_reaping[i] = false;
        orphan_reap[i] = false;
        spin_unlock(&table_lock);

        /* page_init must already have run. Do not nest allocator locks
         * under the table lock, even though A currently only masks IRQs. */
        void *stack = page_alloc();
        spin_lock(&table_lock);
        if (stack == NULL) {
            clear_slot(&proc_table[i]);
            stacks[i].busy = false;
            stacks[i].first_entry = NULL;
            stacks[i].first_run_pending = false;
            stacks[i].ever_dispatched = false;
            slice_ticks[i] = 0;
            resched_pending[i] = false;
            wait_reaping[i] = false;
            orphan_reap[i] = false;
            spin_unlock(&table_lock);
            return -ENOMEM; /* next_pid is intentionally not rolled back. */
        }
        uintptr_t base = (uintptr_t)stack;
        if ((base & (PAGE_SIZE - 1)) != 0 ||
            (uint64_t)base > UINT64_MAX - PAGE_SIZE)
            panic("proc: allocator returned invalid stack page");
        stacks[i].base = stack;
        proc_table[i].kstack = stack;
        stacks[i].busy = false;
        *out = &proc_table[i];
        spin_unlock(&table_lock);
        return 0;
    }
    spin_unlock(&table_lock);
    return -EAGAIN;
}

void proc_release_slot(struct proc *p)
{
    require_initialized();
    spin_lock(&table_lock);
    size_t i = slot_index(p);
    if (i == NPROC || p->state != EMBRYO || p == current_proc ||
        stacks[i].busy || stacks[i].ever_dispatched)
        panic("proc_release_slot: invalid reservation");
    bool queued = false;
    if (runqueue_contains(&ready_queue, p, &queued) != 0 || queued)
        panic("proc_release_slot: process still in ready queue");
    if (p->aspace || p->trapframe || p->cwd)
        panic("proc_release_slot: resources still owned");
    for (size_t fd = 0; fd < NOFILE; fd++)
        if (p->fds[fd] != NULL)
            panic("proc_release_slot: fd still owned");
    void *stack = stacks[i].base;
    if (stack == NULL || p->kstack != stack)
        panic("proc_release_slot: invalid stack ownership");
    stacks[i].busy = true;
    stacks[i].base = NULL;
    p->kstack = NULL;
    spin_unlock(&table_lock);
    page_free(stack);
    spin_lock(&table_lock);
    clear_slot(p);
    stacks[i].busy = false;
    stacks[i].first_entry = NULL;
    stacks[i].first_run_pending = false;
    stacks[i].ever_dispatched = false;
    slice_ticks[i] = 0;
    resched_pending[i] = false;
    wait_reaping[i] = false;
    orphan_reap[i] = false;
    spin_unlock(&table_lock);
}

#ifdef __riscv
bool proc_boot_exclusive(void)
{
    uint64_t flags = arch_irq_save();
    bool boot = !(flags & ARCH_SSTATUS_SIE) && initialized &&
                !scheduler_started && current_proc == NULL;
    arch_irq_restore(flags);
    return boot;
}
#endif

struct proc *proc_current(void)
{
    if (!initialized)
        return NULL;
    spin_lock(&table_lock);
    struct proc *p = current_proc;
    spin_unlock(&table_lock);
    return p;
}

int proc_prepare_first_run(struct proc *p, proc_first_entry_fn entry)
{
    require_initialized();
    if (p == NULL || entry == NULL)
        return -EINVAL;

    spin_lock(&table_lock);
    size_t i = slot_index(p);
    if (i == NPROC) {
        spin_unlock(&table_lock);
        return -EINVAL;
    }
    if (p->state != EMBRYO || p == current_proc || stacks[i].busy ||
        stacks[i].ever_dispatched) {
        spin_unlock(&table_lock);
        return -EBUSY;
    }
    if (stacks[i].base == NULL || p->kstack != stacks[i].base ||
        p->aspace == NULL || p->trapframe == NULL) {
        spin_unlock(&table_lock);
        return -EINVAL;
    }

    uintptr_t base = (uintptr_t)stacks[i].base;
    if ((base & (PAGE_SIZE - 1)) != 0 ||
        (uint64_t)base > UINT64_MAX - PAGE_SIZE)
        panic("proc_prepare_first_run: invalid stack ownership");
    uint64_t top = (uint64_t)base + PAGE_SIZE;
    if (top == 0 || (top & 15U) != 0)
        panic("proc_prepare_first_run: invalid stack top");

    /* The A context-switch assembly consumes exactly this frozen layout. */
    volatile unsigned char *raw = (volatile unsigned char *)&p->context;
    for (size_t b = 0; b < sizeof(p->context); b++)
        raw[b] = 0;
    p->context.ra = (uint64_t)(uintptr_t)&proc_first_run_entry;
    p->context.sp = top;
    stacks[i].first_entry = entry;
    stacks[i].first_run_pending = true;
    spin_unlock(&table_lock);
    return 0;
}

int proc_publish_runnable(struct proc *p)
{
    require_initialized();
    if (p == NULL)
        return -EINVAL;

    size_t i;
    struct aspace *as;
    struct trapframe *tf;
    void *stack;
    uint64_t initial_ra;
    uint64_t initial_sp;

    spin_lock(&table_lock);
    i = slot_index(p);
    if (i == NPROC) {
        spin_unlock(&table_lock);
        return -EINVAL;
    }
    if (p->state != EMBRYO || p == current_proc || stacks[i].busy ||
        stacks[i].ever_dispatched) {
        spin_unlock(&table_lock);
        return -EBUSY;
    }
    if (stacks[i].base == NULL || p->kstack != stacks[i].base) {
        spin_unlock(&table_lock);
        return -ECORRUPT;
    }

    as = p->aspace;
    tf = p->trapframe;
    stack = stacks[i].base;
    if (as == NULL || tf == NULL || stacks[i].first_entry == NULL ||
        !stacks[i].first_run_pending ||
        p->context.ra != (uint64_t)(uintptr_t)&proc_first_run_entry) {
        spin_unlock(&table_lock);
        return -EINVAL;
    }

    uintptr_t base = (uintptr_t)stack;
    if ((uint64_t)base > UINT64_MAX - PAGE_SIZE)
        panic("proc_publish_runnable: kernel stack range overflow");
    uintptr_t top = base + PAGE_SIZE;
    initial_ra = p->context.ra;
    initial_sp = p->context.sp;
    if (initial_ra == 0 || initial_sp <= (uint64_t)base ||
        initial_sp > (uint64_t)top || (initial_sp & 15U) != 0) {
        spin_unlock(&table_lock);
        return -EINVAL;
    }

    int qstatus = runqueue_validate(&ready_queue);
    if (qstatus != 0) {
        spin_unlock(&table_lock);
        return qstatus;
    }

    /* Validate A's borrowed getter outside table_lock. The busy marker keeps
     * the EMBRYO reservation and its owned resources from being released. */
    stacks[i].busy = true;
    spin_unlock(&table_lock);
    bool pair_matches = as_trapframe(as) == tf;

    spin_lock(&table_lock);
    if (slot_index(p) != i || p->state != EMBRYO || !stacks[i].busy ||
        stacks[i].base != stack || p->kstack != stack ||
        p->aspace != as || p->trapframe != tf)
        panic("proc_publish_runnable: reservation changed during validation");
    stacks[i].busy = false;
    if (!pair_matches) {
        spin_unlock(&table_lock);
        return -EINVAL;
    }
    if (p->context.ra != initial_ra || p->context.sp != initial_sp) {
        spin_unlock(&table_lock);
        return -EBUSY;
    }

    /* State and queue membership become visible as one table-lock operation. */
    p->state = RUNNABLE;
    int result = runqueue_push(&ready_queue, p);
    if (result != 0)
        p->state = EMBRYO;
    spin_unlock(&table_lock);
    return result;
}

int proc_unpublish_runnable(struct proc *p)
{
    require_initialized();
    if (p == NULL)
        return -EINVAL;

    spin_lock(&table_lock);
    size_t i = slot_index(p);
    if (i == NPROC) {
        spin_unlock(&table_lock);
        return -EINVAL;
    }
    if (p == current_proc) {
        spin_unlock(&table_lock);
        return -EBUSY;
    }
    if (p->state != RUNNABLE) {
        spin_unlock(&table_lock);
        return -ENOENT;
    }
    if (stacks[i].ever_dispatched) {
        spin_unlock(&table_lock);
        return -EBUSY;
    }

    int result = runqueue_remove(&ready_queue, p);
    if (result == -ENOENT)
        result = -ECORRUPT;
    if (result == 0)
        p->state = EMBRYO;
    spin_unlock(&table_lock);
    return result;
}

int proc_ready_count(size_t *out)
{
    require_initialized();
    if (out == NULL)
        return -EINVAL;
    *out = 0;
    spin_lock(&table_lock);
    int result = runqueue_count(&ready_queue, out);
    spin_unlock(&table_lock);
    return result;
}

static int proc_ready_validate_locked(void)
{
    int result = runqueue_validate(&ready_queue);
    if (result != 0)
        return result;

    size_t runnable_count = 0;
    size_t running_count = 0;
    for (size_t i = 0; i < NPROC; i++) {
        struct proc *p = &proc_table[i];
        bool queued = false;
        if (stacks[i].first_run_pending !=
            (stacks[i].first_entry != NULL))
            return -ECORRUPT;
        if (stacks[i].first_run_pending &&
            p->context.ra != (uint64_t)(uintptr_t)&proc_first_run_entry)
            return -ECORRUPT;
        result = runqueue_contains(&ready_queue, p, &queued);
        if (result != 0)
            return result;
        if (p->state == SLEEPING) {
            if (sleep_channels[i] == NULL || queued || current_proc == p ||
                !stacks[i].ever_dispatched || stacks[i].busy ||
                stacks[i].base == NULL || p->kstack != stacks[i].base ||
                p->aspace == NULL || p->trapframe == NULL)
                return -ECORRUPT;
            if (sleep_timed[i]) {
                if (sleep_channels[i] != &timed_sleep_channel ||
                    sleep_deadlines[i] == 0)
                    return -ECORRUPT;
            } else if (sleep_deadlines[i] != 0 ||
                       sleep_channels[i] == &timed_sleep_channel) {
                return -ECORRUPT;
            }
        } else if (sleep_channels[i] != NULL || sleep_timed[i] ||
                   sleep_deadlines[i] != 0) {
            return -ECORRUPT;
        }
        if (p->state == RUNNABLE) {
            runnable_count++;
            if (!queued || stacks[i].busy || stacks[i].base == NULL ||
                p->kstack != stacks[i].base || p->aspace == NULL ||
                p->trapframe == NULL || p->context.ra == 0 ||
                (!stacks[i].first_run_pending &&
                 !stacks[i].ever_dispatched)) {
                return -ECORRUPT;
            }
            if (stacks[i].first_run_pending) {
                if (stacks[i].first_entry == NULL ||
                    p->context.ra !=
                        (uint64_t)(uintptr_t)&proc_first_run_entry)
                    return -ECORRUPT;
            } else if (stacks[i].first_entry != NULL) {
                return -ECORRUPT;
            }
            uintptr_t base = (uintptr_t)stacks[i].base;
            if ((uint64_t)base > UINT64_MAX - PAGE_SIZE)
                return -ECORRUPT;
            uint64_t top = (uint64_t)base + PAGE_SIZE;
            if (p->context.sp <= (uint64_t)base || p->context.sp > top ||
                (p->context.sp & 15U) != 0)
                return -ECORRUPT;
        } else if (queued) {
            return -ECORRUPT;
        }
        if (p->state == RUNNING) {
            running_count++;
            if (current_proc != p || !stacks[i].ever_dispatched ||
                stacks[i].busy || stacks[i].base == NULL ||
                p->kstack != stacks[i].base || p->aspace == NULL ||
                p->trapframe == NULL)
                return -ECORRUPT;
        }
        if (current_proc == p && p->state != RUNNING)
            return -ECORRUPT;
    }

    if (current_proc == NULL) {
        if (running_count != 0)
            return -ECORRUPT;
    } else if (slot_index(current_proc) == NPROC || running_count != 1) {
        return -ECORRUPT;
    }

    size_t actual_count = 0;
    result = runqueue_count(&ready_queue, &actual_count);
    if (result == 0 && actual_count != runnable_count)
        result = -ECORRUPT;
    return result;
}

int proc_ready_validate(void)
{
    require_initialized();
    spin_lock(&table_lock);
    int result = proc_ready_validate_locked();
    spin_unlock(&table_lock);
    return result;
}

/*
 * Wait for an interrupt while the scheduler owns the hart and no process is
 * current.  The ready-queue check and WFI are performed with SIE disabled.
 * Consequently, an interrupt arriving after the empty check remains pending
 * until WFI observes it; after WFI we briefly enable SIE so the pending trap
 * can run, then close the window again before the scheduler rechecks state.
 *
 * A's timer setup must leave the relevant local source (STIE) enabled.  This
 * function deliberately does not initialize, rearm, or otherwise own A's
 * timer.  The host build substitutes a deterministic interrupt hook and does
 * not claim to emulate WFI or asynchronous hardware delivery.
 */
static void proc_arch_idle_wait(void)
{
#if defined(__riscv)
    uint64_t irq_flags = arch_irq_save();
    if ((irq_flags & ARCH_SSTATUS_SIE) != 0)
        panic("proc idle: entered with SIE enabled");

    __asm__ volatile("wfi" ::: "memory");

    /*
     * WFI may return with a locally enabled interrupt pending while global
     * SIE is still clear.  Open SIE only after WFI so that pending interrupt
     * is delivered, then immediately restore the scheduler's SIE-off rule.
     * If a trap is taken, A's trap return also leaves SIE disabled.
     */
    /* arch_irq_restore accepts saved flags only. */
    __asm__ volatile("csrsi sstatus, 2\n\tcsrci sstatus, 2" ::: "memory");
#else
    proc_host_idle_wait();
#endif
}

void proc_scheduler_idle_wait(void)
{
    require_initialized();
    if (!scheduler_started)
        panic("proc idle: scheduler not started");

    spin_assert_schedulable();

    spin_lock(&table_lock);
    if (current_proc != NULL || proc_ready_validate_locked() != 0)
        panic("proc idle: invalid scheduler state before wait");

    size_t ready = 0;
    int result = runqueue_count(&ready_queue, &ready);
    if (result != 0)
        panic("proc idle: ready-queue count failed");
    spin_unlock(&table_lock);

    /* A wakeup may already have made work runnable; never sleep over it. */
    if (ready != 0)
        return;

    spin_assert_schedulable();
    proc_arch_idle_wait();
    spin_assert_schedulable();
}

int proc_schedule_relinquish(struct proc **old_out)
{
    require_initialized();
    if (old_out == NULL)
        return -EINVAL;
    *old_out = NULL;
    spin_assert_schedulable();

    spin_lock(&table_lock);
    int result = proc_ready_validate_locked();
    if (result != 0) {
        spin_unlock(&table_lock);
        return result;
    }

    struct proc *old = current_proc;
    if (old == NULL) {
        spin_unlock(&table_lock);
        return -EAGAIN;
    }
    if (old->state != RUNNING) {
        spin_unlock(&table_lock);
        return -ECORRUPT;
    }

    size_t old_index = slot_index(old);
    old->state = RUNNABLE;
    slice_ticks[old_index] = 0;
    resched_pending[old_index] = false;
    result = runqueue_push(&ready_queue, old);
    if (result != 0) {
        old->state = RUNNING;
        spin_unlock(&table_lock);
        return result;
    }
    current_proc = NULL;
    result = proc_ready_validate_locked();
    if (result != 0)
        panic("proc_schedule_relinquish: invariant failure after transition");
    *old_out = old;
    spin_unlock(&table_lock);
    spin_assert_schedulable();
    return 0;
}

int proc_schedule_dispatch(struct proc **next_out)
{
    require_initialized();
    if (next_out == NULL)
        return -EINVAL;
    *next_out = NULL;
    spin_assert_schedulable();

    spin_lock(&table_lock);
    int result = proc_ready_validate_locked();
    if (result != 0) {
        spin_unlock(&table_lock);
        return result;
    }
    if (current_proc != NULL) {
        spin_unlock(&table_lock);
        return -EBUSY;
    }

    struct proc *next = NULL;
    result = runqueue_pop(&ready_queue, &next);
    if (result != 0) {
        spin_unlock(&table_lock);
        return result;
    }
    if (next == NULL || next->state != RUNNABLE)
        panic("proc_schedule_dispatch: invalid ready-queue result");
    if (next->context_switches == UINT64_MAX)
        panic("proc_schedule_dispatch: context-switch counter overflow");

    next->state = RUNNING;
    current_proc = next;
    size_t next_index = slot_index(next);
    stacks[next_index].ever_dispatched = true;
    slice_ticks[next_index] = 0;
    resched_pending[next_index] = false;
    next->context_switches++;
    result = proc_ready_validate_locked();
    if (result != 0)
        panic("proc_schedule_dispatch: invariant failure after transition");
    *next_out = next;
    spin_unlock(&table_lock);
    spin_assert_schedulable();
    return 0;
}

struct aspace *proc_aspace(struct proc *p)
{
    return p ? p->aspace : NULL;
}

struct trapframe *proc_trapframe(struct proc *p)
{
    return p ? p->trapframe : NULL;
}

int proc_bind_aspace(struct proc *p, struct aspace *as)
{
    require_initialized();
    if (p == NULL || as == NULL)
        return -EINVAL;

    /*
     * Never inspect A's private struct aspace.  A supplies the matching
     * borrowed trapframe through its public accessor.  Until ownership is
     * transferred, the caller remains responsible for as_destroy(as).
     */
    struct trapframe *tf = as_trapframe(as);
    if (tf == NULL || ((uintptr_t)tf % _Alignof(struct trapframe)) != 0)
        return -EINVAL;

    spin_lock(&table_lock);
    size_t i = slot_index(p);
    if (i == NPROC) {
        spin_unlock(&table_lock);
        return -EINVAL;
    }
    if (p->state != EMBRYO || p == current_proc || stacks[i].busy ||
        stacks[i].base == NULL || p->kstack != stacks[i].base ||
        p->aspace != NULL || p->trapframe != NULL) {
        spin_unlock(&table_lock);
        return -EBUSY;
    }
    /* An A-owned aspace may have exactly one B process owner. */
    for (size_t j = 0; j < NPROC; j++) {
        if (proc_table[j].aspace == as) {
            spin_unlock(&table_lock);
            return -EBUSY;
        }
    }

    /* Pair publication is one critical section; EMBRYO is not schedulable. */
    p->aspace = as;
    p->trapframe = tf;
    spin_unlock(&table_lock);
    return 0;
}

int proc_exec_commit(struct aspace *next, struct aspace **old_out)
{
    require_initialized();
    if (old_out == NULL)
        return -EINVAL;
    *old_out = NULL;
    if (next == NULL)
        return -EINVAL;

    /* Validate A's borrowed getter outside table_lock, matching the existing
     * publish/bind protocol.  The current process owns old_as throughout this
     * S-mode syscall continuation on the single-hart kernel. */
    struct trapframe *next_tf = as_trapframe(next);
    if (next_tf == NULL ||
        ((uintptr_t)next_tf % _Alignof(struct trapframe)) != 0)
        return -EINVAL;

    struct proc *p = proc_current();
    if (p == NULL)
        return -EAGAIN;
    struct aspace *old = p->aspace;
    struct trapframe *old_tf = p->trapframe;
    if (old == NULL || old_tf == NULL || old == next ||
        as_trapframe(old) != old_tf || next_tf == old_tf)
        return -EINVAL;

    spin_lock(&table_lock);
    size_t i = slot_index(p);
    if (i == NPROC || current_proc != p || p->state != RUNNING) {
        spin_unlock(&table_lock);
        return -EAGAIN;
    }
    if (stacks[i].busy || stacks[i].base == NULL ||
        p->kstack != stacks[i].base) {
        spin_unlock(&table_lock);
        return -EBUSY;
    }
    if (p->aspace != old || p->trapframe != old_tf) {
        spin_unlock(&table_lock);
        return -EBUSY;
    }

    /* An address space may have exactly one process owner. */
    for (size_t j = 0; j < NPROC; ++j) {
        if (proc_table[j].aspace == next) {
            spin_unlock(&table_lock);
            return -EBUSY;
        }
    }

    /* Publish the new pair as one process-table transaction.  PID, parent,
     * kernel stack, FD/cwd ownership, counters and scheduler state are intact. */
    p->aspace = next;
    p->trapframe = next_tf;
    *old_out = old;
    spin_unlock(&table_lock);
    return 0;
}

int proc_unbind_aspace(struct proc *p)
{
    require_initialized();
    if (p == NULL)
        return -EINVAL;

    spin_lock(&table_lock);
    size_t i = slot_index(p);
    if (i == NPROC) {
        spin_unlock(&table_lock);
        return -EINVAL;
    }
    if (p->state != EMBRYO || p == current_proc || stacks[i].busy) {
        spin_unlock(&table_lock);
        return -EBUSY;
    }

    struct aspace *as = p->aspace;
    struct trapframe *tf = p->trapframe;
    if (as == NULL && tf == NULL) {
        spin_unlock(&table_lock);
        return 0; /* Idempotent construction rollback. */
    }
    if (as == NULL || tf == NULL)
        panic("proc_unbind_aspace: incomplete address-space binding");
    if (stacks[i].base == NULL || p->kstack != stacks[i].base)
        panic("proc_unbind_aspace: kernel stack ownership mismatch");

    /*
     * Keep the pair registered while destruction runs so another process
     * cannot claim the same aspace.  The EMBRYO is not schedulable, and busy
     * prevents release/reuse.  The destroy call must not run under table_lock.
     */
    stacks[i].busy = true;
    spin_unlock(&table_lock);

    if (as_trapframe(as) != tf)
        panic("proc_unbind_aspace: trapframe does not belong to address space");
    as_destroy(as);

    spin_lock(&table_lock);
    if (slot_index(p) != i || p->state != EMBRYO || !stacks[i].busy ||
        p->aspace != as || p->trapframe != tf)
        panic("proc_unbind_aspace: reservation changed during destroy");
    p->aspace = NULL;
    p->trapframe = NULL;
    stacks[i].busy = false;
    spin_unlock(&table_lock);
    return 0;
}

uint64_t proc_kstack_top(struct proc *p)
{
    if (!initialized)
        return 0;
    spin_lock(&table_lock);
    size_t i = slot_index(p);
    uint64_t top = 0;
    if (i != NPROC && p->state != UNUSED && !stacks[i].busy &&
        stacks[i].base != NULL && p->kstack == stacks[i].base) {
        uint64_t base = (uint64_t)(uintptr_t)stacks[i].base;
        if ((base & (PAGE_SIZE - 1)) == 0 &&
            base <= UINT64_MAX - PAGE_SIZE) {
            uint64_t end = base + PAGE_SIZE;
            if (end != 0 && end % 16 == 0)
                top = end;
        }
    }
    spin_unlock(&table_lock);
    return top;
}

pid_t proc_pid(struct proc *p)
{
    return p ? p->pid : (pid_t)-1;
}

struct proc *proc_lookup_pid(pid_t pid)
{
    if (!initialized || pid <= 0)
        return NULL;
    spin_lock(&table_lock);
    struct proc *found = NULL;
    for (size_t i = 0; i < NPROC; i++) {
        if (proc_table[i].state != UNUSED && proc_table[i].pid == pid) {
            found = &proc_table[i];
            break;
        }
    }
    spin_unlock(&table_lock);
    return found;
}

static bool proc_has_c_resources(const struct proc *p)
{
    if (p->cwd != NULL)
        return true;
    for (size_t fd = 0; fd < NOFILE; fd++)
        if (p->fds[fd] != NULL)
            return true;
    return false;
}

static void proc_copy_name(char dst[16], const char src[16])
{
    size_t i = 0;
    for (; i + 1 < 16 && src[i] != '\0'; i++)
        dst[i] = src[i];
    dst[i] = '\0';
}

static struct proc *checked_user_context(struct trapframe *tf)
{
    spin_assert_schedulable();
    struct proc *p = proc_current();
    if (!scheduler_started || !p || p->state != RUNNING || !tf ||
        p->trapframe != tf || !p->aspace || as_trapframe(p->aspace) != tf ||
        !proc_kstack_top(p))
        panic("invalid user return context");
    return p;
}

static _Noreturn void fork_first_user_return(struct proc *child)
{
    if (checked_user_context(child->trapframe) != child ||
        child->trapframe->a0 != 0)
        panic("invalid fork return context");
    arch_user_return(child);
}

/*
 * Mounted builds inherit file resources before publishing the child.
 * A owns as_clone(); B owns PCB, stack, parent and scheduler publication.
 */
int proc_fork(void)
{
    require_initialized();

    uint64_t irq_flags = arch_irq_save();
    spin_assert_schedulable();

    spin_lock(&table_lock);
    struct proc *parent = current_proc;
    if (parent == NULL || parent->state != RUNNING ||
        parent->aspace == NULL || parent->trapframe == NULL) {
        spin_unlock(&table_lock);
        arch_irq_restore(irq_flags);
        return -EINVAL;
    }
#ifndef B_C_FS_MOUNT
    if (proc_has_c_resources(parent)) {
        spin_unlock(&table_lock);
        arch_irq_restore(irq_flags);
        return -ENOTSUP;
    }
#endif
    struct aspace *parent_as = parent->aspace;
    struct trapframe *parent_tf = parent->trapframe;
    spin_unlock(&table_lock);

    if (as_trapframe(parent_as) != parent_tf) {
        arch_irq_restore(irq_flags);
        panic("proc_fork: parent address-space binding mismatch");
    }

    struct proc *child = NULL;
    int result = proc_reserve_slot(&child);
    if (result != 0) {
        arch_irq_restore(irq_flags);
        return result;
    }

    struct aspace *child_as = NULL;
    result = as_clone(parent_as, &child_as);
    if (result != 0 || child_as == NULL) {
        proc_release_slot(child);
        arch_irq_restore(irq_flags);
        return result != 0 ? result : -ENOMEM;
    }

    result = proc_bind_aspace(child, child_as);
    if (result != 0) {
        as_destroy(child_as);
        proc_release_slot(child);
        arch_irq_restore(irq_flags);
        return result;
    }

    struct trapframe *child_tf = proc_trapframe(child);
    if (child_tf == NULL || child_tf == parent_tf) {
        (void)proc_unbind_aspace(child);
        proc_release_slot(child);
        arch_irq_restore(irq_flags);
        panic("proc_fork: cloned trapframe is not independent");
    }

    /* as_clone copies user state but deliberately leaves kernel_* untrusted. */
    child_tf->a0 = 0;

    spin_lock(&table_lock);
    if (parent != current_proc || parent->state != RUNNING ||
        child->state != EMBRYO || child->parent != NULL) {
        spin_unlock(&table_lock);
        (void)proc_unbind_aspace(child);
        proc_release_slot(child);
        arch_irq_restore(irq_flags);
        panic("proc_fork: process ownership changed during construction");
    }
    child->parent = parent;
    proc_copy_name(child->name, parent->name);
    spin_unlock(&table_lock);

    result = proc_prepare_first_run(child, fork_first_user_return);
    if (result != 0) {
        (void)proc_unbind_aspace(child);
        proc_release_slot(child);
        arch_irq_restore(irq_flags);
        return result;
    }

    pid_t child_pid = proc_pid(child);
    if (child_pid <= 0) {
        (void)proc_unbind_aspace(child);
        proc_release_slot(child);
        arch_irq_restore(irq_flags);
        panic("proc_fork: invalid child PID");
    }

    /* Publish only after the clone, return value, parent and context are ready. */
#ifdef B_C_FS_MOUNT
    result = fd_inherit(parent, child);
#endif
    if (!result) result = proc_publish_runnable(child);
    if (result != 0) {
#ifdef B_C_FS_MOUNT
        fd_rollback(child);
#endif
        (void)proc_unbind_aspace(child);
        proc_release_slot(child);
        arch_irq_restore(irq_flags);
        return result;
    }

    arch_irq_restore(irq_flags);
    return child_pid;
}

/* Final PCB release is distinct from EMBRYO construction rollback.
 * table_lock protects all callers. Never release a live stack here. */
static void proc_finish_zombie_locked(struct proc *p, size_t i)
{
    if (i >= NPROC || p != &proc_table[i] || p->state != ZOMBIE ||
        p == current_proc || p == exiting_proc || wait_reaping[i] ||
        stacks[i].busy || stacks[i].base || p->kstack || p->aspace ||
        p->trapframe || proc_has_c_resources(p))
        panic("unsafe zombie release");
    stacks[i].first_entry = NULL;
    stacks[i].first_run_pending = false;
    stacks[i].ever_dispatched = false;
    clear_slot(p);
}

/*
 * Wait uses a condition lock separate from table_lock.  Exit takes the same
 * lock before publishing ZOMBIE and waking waiters, so scan-to-sleep cannot
 * lose a wakeup.  User memory is copied with A copyout() outside table_lock;
 * a failed copy leaves the child ZOMBIE and waitable.
 */
int proc_wait(uint64_t user_status)
{
    require_initialized();
    if (!scheduler_started)
        return -EINVAL;

    uint64_t irq_flags = arch_irq_save();
    spin_assert_schedulable();
    spin_lock(&wait_lock);

    for (;;) {
        spin_lock(&table_lock);
        struct proc *parent = current_proc;
        size_t parent_index = slot_index(parent);
        if (parent == NULL || parent_index == NPROC ||
            parent->state != RUNNING || parent->aspace == NULL) {
            spin_unlock(&table_lock);
            spin_unlock(&wait_lock);
            arch_irq_restore(irq_flags);
            return -EINVAL;
        }

        bool has_child = false;
        bool has_pending_child = false;
        bool blocked_by_c_resources = false;
        struct proc *zombie = NULL;
        size_t zombie_index = NPROC;
        for (size_t i = 0; i < NPROC; i++) {
            struct proc *child = &proc_table[i];
            if (child->state == UNUSED || child->parent != parent)
                continue;
            has_child = true;
            if (child->state != ZOMBIE || wait_reaping[i] ||
                stacks[i].busy || stacks[i].base != NULL ||
                child->kstack != NULL || child->aspace != NULL ||
                child->trapframe != NULL) {
                /* A live or not-yet-reaped child can still satisfy wait(). */
                has_pending_child = true;
                continue;
            }
            if (proc_has_c_resources(child)) {
                blocked_by_c_resources = true;
                continue;
            }
            zombie = child;
            zombie_index = i;
            break;
        }

        if (!has_child) {
            spin_unlock(&table_lock);
            spin_unlock(&wait_lock);
            arch_irq_restore(irq_flags);
            return -ECHILD;
        }

        /*
         * A C-owned resource blocks only that particular zombie.  Do not
         * fail wait() while another child can still exit and be reaped.
         * Return ENOTSUP only when every remaining child is terminal but
         * blocked on a C resource reference.
         */
        if (zombie == NULL && blocked_by_c_resources && !has_pending_child) {
            spin_unlock(&table_lock);
            spin_unlock(&wait_lock);
            arch_irq_restore(irq_flags);
            return -ENOTSUP;
        }

        if (zombie != NULL) {
            pid_t pid = zombie->pid;
            int32_t status = zombie->exit_status;
            struct aspace *parent_as = parent->aspace;
            wait_reaping[zombie_index] = true;
            spin_unlock(&table_lock);
            spin_unlock(&wait_lock);

            int copy_result = 0;
            if (user_status != 0)
                copy_result = copyout(parent_as, user_status,
                                      &status, sizeof(status));

            spin_lock(&wait_lock);
            spin_lock(&table_lock);
            if (zombie->state != ZOMBIE || zombie->parent != parent ||
                !wait_reaping[zombie_index] || stacks[zombie_index].busy ||
                stacks[zombie_index].base != NULL || zombie->kstack != NULL ||
                zombie->aspace != NULL || zombie->trapframe != NULL)
                panic("proc_wait: zombie reservation changed");

            wait_reaping[zombie_index] = false;
            if (copy_result != 0) {
                spin_unlock(&table_lock);
                spin_unlock(&wait_lock);
                arch_irq_restore(irq_flags);
                return copy_result;
            }

            if (proc_has_c_resources(zombie)) {
                spin_unlock(&table_lock);
                spin_unlock(&wait_lock);
                arch_irq_restore(irq_flags);
                return -ENOTSUP;
            }

            proc_finish_zombie_locked(zombie, zombie_index);
            spin_unlock(&table_lock);
            spin_unlock(&wait_lock);
            arch_irq_restore(irq_flags);
            return pid;
        }

        spin_unlock(&table_lock);
        /* Returns with wait_lock held; the next loop iteration rescans. */
        proc_sleep(&wait_channel, &wait_lock);
    }
}

/*
 * Called only by the scheduler continuation, after arch_context_switch has
 * moved execution off the exiting process's kernel stack. The ZOMBIE PCB is
 * retained for a future proc_wait. In mounted builds proc_exit already
 * detached files under fd_lock and released them before becoming ZOMBIE.
 */
void proc_scheduler_reap_exited(void)
{
    require_initialized();
    spin_assert_schedulable();

    spin_lock(&table_lock);
    struct proc *p = exiting_proc;
    if (p == NULL) {
        spin_unlock(&table_lock);
        return;
    }
    size_t i = slot_index(p);
    if (i == NPROC || p->state != ZOMBIE || p == current_proc ||
        !stacks[i].busy || stacks[i].base == NULL ||
        p->kstack != stacks[i].base)
        panic("proc_scheduler_reap_exited: invalid exit reservation");

    void *stack = stacks[i].base;
    struct aspace *as = p->aspace;
    struct trapframe *tf = p->trapframe;
    stacks[i].base = NULL;
    p->kstack = NULL;
    p->aspace = NULL;
    p->trapframe = NULL;
    spin_unlock(&table_lock);

    if ((as == NULL) != (tf == NULL))
        panic("proc_scheduler_reap_exited: incomplete address-space pair");
    if (as != NULL) {
        if (as_trapframe(as) != tf)
            panic("proc_scheduler_reap_exited: address-space pair mismatch");
        as_destroy(as);
    }
    page_free(stack);
    spin_lock(&table_lock);
    if (exiting_proc != p || p->state != ZOMBIE ||
        stacks[i].base != NULL || p->kstack != NULL ||
        p->aspace != NULL || p->trapframe != NULL)
        panic("proc_scheduler_reap_exited: reservation changed");
    stacks[i].busy = false;
    stacks[i].first_entry = NULL;
    stacks[i].first_run_pending = false;
    stacks[i].ever_dispatched = false;
    slice_ticks[i] = 0;
    resched_pending[i] = false;
    exiting_proc = NULL;

    /*
     * A child whose parent exited has nobody left to Wait for it.  Reclaim
     * its PCB now only when B/A execution resources and all C-owned refs are
     * already gone.  Otherwise retain the orphan ZOMBIE for C integration.
     */
#if defined(B_PHASE3) && defined(__riscv) && !defined(B_VERIFY)
    bool initial = p->pid == 1 && !p->parent;
#ifdef B_WORKLOAD
    int32_t workload_status = p->exit_status;
#else
    initial = initial && p->exit_status == 7;
#endif
#endif
    bool auto_reap = orphan_reap[i];
#ifdef B_PHASE3
    /* INIT has no parent. Never release a PCB with outstanding file refs. */
    auto_reap |= p->pid == 1 && !p->parent;
#endif
#ifdef B_VERIFY
    extern void b_after_reap(int, pid_t, int32_t);
    pid_t retired = p->pid;
    int32_t status = p->exit_status;
    extern int b_role(struct proc *);
    int role = b_role(p);
    auto_reap |= role >= 2;
#endif
    if (auto_reap && !wait_reaping[i] && !proc_has_c_resources(p)) {
        proc_finish_zombie_locked(p, i);
    }
    spin_unlock(&table_lock);
#ifdef B_VERIFY
    if (role)
        b_after_reap(role, retired, status);
#elif defined(B_PHASE3) && defined(__riscv)
    if (initial) {
        extern void uart_puts(const char *);
        if (proc_lookup_pid(1))
            panic("INIT retained");
#ifdef B_WORKLOAD
        extern void b_finish(int);
        b_finish(workload_status);
        uart_puts("B4 workload retired\n");
#endif
        uart_puts("Phase3: INIT retired\n");
    }
#endif
}

_Noreturn void proc_exit(int32_t status)
{
    require_initialized();
    uint64_t irq_flags = arch_irq_save();
    (void)irq_flags;
    spin_assert_schedulable();

    if (!scheduler_started)
        panic("proc_exit: scheduler not started");
#ifdef B_C_FS_MOUNT
    // Last put may sleep. Keep a RUNNING owner and no process locks.
    if (!current_proc || current_proc->state != RUNNING)
        panic("exit without current process");
    struct fd_resources owned;
    fd_detach(current_proc, &owned);
    arch_irq_restore(irq_flags);
    fd_release(&owned);
    (void)arch_irq_save();
#endif

    /*
     * Match proc_wait's condition-lock order: wait_lock -> table_lock.
     * This makes publishing ZOMBIE and waking a sleeping parent atomic with
     * respect to the parent's scan-to-sleep transition.
     */
    spin_lock(&wait_lock);
    spin_lock(&table_lock);
    struct proc *old = current_proc;
    size_t i = slot_index(old);
    if (old == NULL || i == NPROC || old->state != RUNNING ||
        exiting_proc != NULL || stacks[i].busy ||
        stacks[i].base == NULL || old->kstack != stacks[i].base)
        panic("proc_exit: no valid RUNNING process");

    if (proc_ready_validate_locked() != 0)
        panic("proc_exit: scheduler invariant invalid before exit");

#ifdef B_PHASE3
    if (held_mutexes[i])
        panic("exit while owning mutex");
#endif
    // A live init owns both runnable and already-zombie descendants.
    // The bootstrap tests can terminate PID 1; only then use auto-reap.
    struct proc *adopter = NULL;
    /* Both normal and phase3 boot the same INIT and wait for its orphans. */
#if defined(B_PHASE3) || (defined(H2_BOOT) && !defined(H2_EXEC_PROBE))
    for (size_t j = 0; j < NPROC; ++j) {
        struct proc *p = &proc_table[j];
        if (p != old && p->pid == 1 &&
            (p->state == RUNNABLE || p->state == SLEEPING || p->state == RUNNING))
            adopter = p;
    }
#endif
    for (size_t child_index = 0; child_index < NPROC; child_index++) {
        struct proc *child = &proc_table[child_index];
        if (child->state == UNUSED || child->parent != old)
            continue;
        child->parent = adopter;
        orphan_reap[child_index] = adopter == NULL;
        if (adopter) continue;
        if (child->state == ZOMBIE && !stacks[child_index].busy &&
            stacks[child_index].base == NULL && child->kstack == NULL &&
            child->aspace == NULL && child->trapframe == NULL &&
            !wait_reaping[child_index] && !proc_has_c_resources(child)) {
            proc_finish_zombie_locked(child, child_index);
        }
    }

    /* Reserve the PCB until the scheduler continuation reclaims its stack. */
    stacks[i].busy = true;
    old->state = ZOMBIE;
    old->exit_status = status;
    sleep_channels[i] = NULL;
    sleep_deadlines[i] = 0;
    sleep_timed[i] = false;
    slice_ticks[i] = 0;
    resched_pending[i] = false;
    current_proc = NULL;
    exiting_proc = old;

    if (proc_ready_validate_locked() != 0)
        panic("proc_exit: scheduler invariant invalid after exit");
    spin_unlock(&table_lock);

    /* Wake parents only after ZOMBIE is visible, while wait_lock is held. */
    proc_wakeup(&wait_channel);
    spin_unlock(&wait_lock);

    /* Never free or return on old's stack. The scheduler reaps after switch. */
    arch_context_switch(&old->context, &scheduler_context);
    panic("proc_exit: exited context resumed");
}

_Noreturn void proc_fault(int32_t reason)
{
    int64_t status = INT64_C(0x100) + (int64_t)reason;
    if (status < INT32_MIN || status > INT32_MAX)
        panic("proc_fault: reason cannot be encoded");
    proc_exit((int32_t)status);
}

/*
 * Start the single-hart scheduler from the boot context. The scheduler owns
 * this saved context for the lifetime of the kernel; processes return here
 * through yield, sleep, or non-returning exit handoff. SIE remains disabled
 * while the scheduler runs, except for the bounded post-WFI window used to
 * deliver a locally enabled pending interrupt.
 *
 * The caller must have initialized the process table. An empty ready queue is
 * a normal idle condition: the scheduler waits for an interrupt and retries
 * dispatch rather than panicking or busy-polling.
 */
_Noreturn void proc_scheduler_start(void)
{
    require_initialized();

    (void)arch_irq_save();
    spin_assert_schedulable();

    if (scheduler_started)
        panic("proc_scheduler_start: already started");
    if (proc_current() != NULL)
        panic("proc_scheduler_start: current process already exists");

#if defined(__riscv) && defined(H2_BOOT)
    mutex_assert_boot_released();
#endif
    scheduler_started = true;

    for (;;) {
        struct proc *next = NULL;
        spin_assert_schedulable();

        int result = proc_schedule_dispatch(&next);
        if (result == -EAGAIN) {
            proc_scheduler_idle_wait();
#if defined(B_VERIFY) && defined(__riscv)
            extern void b_idle_resumed(void);
            b_idle_resumed();
#endif
            continue;
        }
        if (result != 0 || next == NULL)
            panic("proc_scheduler_start: dispatch failed");

        /*
         * A's arch_context_switch saves the scheduler continuation and loads
         * next->context.  It returns here only after a process has yielded
         * back to scheduler_context.  A resumes every context with SIE=0.
         */
        arch_context_switch(&scheduler_context, &next->context);

        /* Any exiting process is now off-CPU and its stack can be freed. */
        proc_scheduler_reap_exited();

        if (proc_current() != NULL)
            panic("proc_scheduler_start: resumed with current process set");
    }
}

void proc_yield(void)
{
    require_initialized();

    /* Save this process's prior SIE state, then obey A's no-lock switch rule. */
    uint64_t irq_flags = arch_irq_save();
    spin_assert_schedulable();

    if (!scheduler_started)
        panic("proc_yield: scheduler not started");

    struct proc *old = NULL;
    int result = proc_schedule_relinquish(&old);
    if (result != 0 || old == NULL)
        panic("proc_yield: no RUNNING current process to relinquish");

    /*
     * The process context is saved on its own kernel stack.  The scheduler
     * dispatches another RUNNABLE process, or this same process if it is the
     * only one.  No lock is held and SIE stays disabled across the switch.
     */
    arch_context_switch(&old->context, &scheduler_context);

    /* This call resumes only after the scheduler has selected old again. */
    if (proc_current() != old || old->state != RUNNING)
        panic("proc_yield: resumed without RUNNING publication");
    arch_irq_restore(irq_flags);
}

void proc_tick(bool from_user)
{
    require_initialized();

    spin_lock(&table_lock);
    if (boot_ticks == UINT64_MAX)
        panic("proc_tick: tick overflow");
    boot_ticks++;

    if (from_user) {
        struct proc *running = current_proc;
        size_t running_index = slot_index(running);
        if (running == NULL || running_index == NPROC ||
            running->state != RUNNING || running->user_ticks == UINT64_MAX)
            panic("proc_tick: user tick without a valid RUNNING process");

        running->user_ticks++;
        if (slice_ticks[running_index] < PROC_TIME_SLICE_TICKS)
            slice_ticks[running_index]++;
        if (slice_ticks[running_index] >= PROC_TIME_SLICE_TICKS)
            resched_pending[running_index] = true;
    }

    /* Timer delivery updates state only; preemption occurs after trap save. */
    for (size_t i = 0; i < NPROC; i++) {
        struct proc *p = &proc_table[i];
        if (p->state != SLEEPING || !sleep_timed[i] ||
            sleep_deadlines[i] > boot_ticks)
            continue;

        sleep_channels[i] = NULL;
        sleep_deadlines[i] = 0;
        sleep_timed[i] = false;
        p->state = RUNNABLE;
        int result = runqueue_push(&ready_queue, p);
        if (result != 0)
            panic("proc_tick: failed to enqueue expired sleeper");
    }
    if (proc_ready_validate_locked() != 0)
        panic("proc_tick: scheduler invariant invalid after timed wakeup");
    spin_unlock(&table_lock);
}

/*
 * A calls this only after saving the complete user trapframe for a user-mode
 * timer interrupt.  The actual context switch is deferred until that point,
 * so proc_tick() itself remains safe for the timer acknowledgement callback.
 */
void proc_preempt_if_needed(void)
{
    require_initialized();
    spin_assert_schedulable();
    spin_lock(&table_lock);
    struct proc *p = current_proc;
    size_t i = slot_index(p);
    bool pending = i != NPROC && p->state == RUNNING &&
                   resched_pending[i];
    spin_unlock(&table_lock);
    if (pending)
        proc_yield();
}

void proc_user_timer_return(struct trapframe *tf, uint64_t entry_status)
{
    /* SPP=0 and SIE=0 at U trap entry. SPIE is owned by A. */
    const uint64_t spp = UINT64_C(1) << 8;
    if (entry_status & (spp | ARCH_SSTATUS_SIE))
        panic("invalid user timer privilege");
    struct proc *interrupted = checked_user_context(tf);
    proc_tick(true);
    proc_preempt_if_needed();
    /* A suspended continuation must resume on the original stack. */
    if (checked_user_context(tf) != interrupted)
        panic("wrong process after user timer");
}

uint64_t proc_uptime_ticks(void)
{
    require_initialized();
    spin_lock(&table_lock);
    uint64_t ticks = boot_ticks;
    spin_unlock(&table_lock);
    return ticks;
}

int proc_sleep_ticks(uint64_t ticks)
{
    require_initialized();
    if (ticks == 0)
        return 0;
    if (!scheduler_started)
        panic("proc_sleep_ticks: scheduler not started");

    /* Keep interrupts disabled from the deadline check through publication. */
    uint64_t irq_flags = arch_irq_save();
    spin_assert_schedulable();
    spin_lock(&table_lock);

    struct proc *old = current_proc;
    size_t i = slot_index(old);
    if (old == NULL || i == NPROC || old->state != RUNNING ||
        sleep_channels[i] != NULL) {
        spin_unlock(&table_lock);
        arch_irq_restore(irq_flags);
        panic("proc_sleep_ticks: no valid RUNNING current process");
    }
    if (ticks > UINT64_MAX - boot_ticks) {
        spin_unlock(&table_lock);
        arch_irq_restore(irq_flags);
        return -EOVERFLOW;
    }
    if (proc_ready_validate_locked() != 0) {
        spin_unlock(&table_lock);
        arch_irq_restore(irq_flags);
        panic("proc_sleep_ticks: scheduler invariant invalid before sleep");
    }

    sleep_channels[i] = &timed_sleep_channel;
    sleep_deadlines[i] = boot_ticks + ticks;
    sleep_timed[i] = true;
    old->state = SLEEPING;
    slice_ticks[i] = 0;
    resched_pending[i] = false;
    current_proc = NULL;
    if (proc_ready_validate_locked() != 0)
        panic("proc_sleep_ticks: scheduler invariant invalid after sleep");

    /* SIE remains disabled and no lock is held across the context switch. */
    spin_unlock(&table_lock);
    arch_context_switch(&old->context, &scheduler_context);

    if (proc_current() != old || old->state != RUNNING ||
        sleep_channels[i] != NULL || sleep_timed[i] ||
        sleep_deadlines[i] != 0)
        panic("proc_sleep_ticks: resumed before deadline wakeup/dispatch");
    arch_irq_restore(irq_flags);
    return 0;
}

void proc_sleep(void *chan, struct spinlock *held)
{
    require_initialized();
    if (chan == NULL || held == NULL || held == &table_lock)
        panic("proc_sleep: invalid channel or condition lock");
    if (!spin_holding(held))
        panic("proc_sleep: condition lock is not held");
    if (!scheduler_started)
        panic("proc_sleep: scheduler not started");

    /*
     * The caller's condition lock prevents a lost wakeup.  Acquire the
     * process-table guard before publishing SLEEPING; wakeup takes the same
     * guard after the caller updates its condition under the condition lock.
     */
    spin_lock(&table_lock);
    struct proc *old = current_proc;
    size_t i = slot_index(old);
    if (old == NULL || i == NPROC || old->state != RUNNING ||
        sleep_channels[i] != NULL) {
        spin_unlock(&table_lock);
        panic("proc_sleep: no valid RUNNING current process");
    }
    if (proc_ready_validate_locked() != 0) {
        spin_unlock(&table_lock);
        panic("proc_sleep: scheduler invariant invalid before sleep");
    }

    sleep_channels[i] = chan;
    sleep_deadlines[i] = 0;
    sleep_timed[i] = false;
    old->state = SLEEPING;
    slice_ticks[i] = 0;
    resched_pending[i] = false;
    current_proc = NULL;
    if (proc_ready_validate_locked() != 0)
        panic("proc_sleep: scheduler invariant invalid after sleep");

    /*
     * Release condition then process-table lock without restoring SIE.  The
     * helper rejects additional nested locks and an SIE-enabled outer entry.
     * The scheduler resumes with no lock held and SIE still disabled.
     */
#ifdef B_VERIFY
    extern void b_sleep_event(struct proc *, void *, bool);
    b_sleep_event(old, chan, false);
#endif
    spin_unlock_pair_for_sched(held, &table_lock);
    arch_context_switch(&old->context, &scheduler_context);

    /* Wakeup made old RUNNABLE; dispatch must have selected it before resume. */
    spin_lock(held);
    if (proc_current() != old || old->state != RUNNING ||
        sleep_channels[i] != NULL)
        panic("proc_sleep: resumed without wakeup/dispatch");
#ifdef B_VERIFY
    b_sleep_event(old, chan, true);
#endif
}

void proc_wakeup(void *chan)
{
    require_initialized();
    if (chan == NULL)
        panic("proc_wakeup: null channel");

    spin_lock(&table_lock);
    if (proc_ready_validate_locked() != 0) {
        spin_unlock(&table_lock);
        panic("proc_wakeup: scheduler invariant invalid before wakeup");
    }

    for (size_t i = 0; i < NPROC; i++) {
        struct proc *p = &proc_table[i];
        if (p->state != SLEEPING || sleep_timed[i] ||
            sleep_channels[i] != chan)
            continue;

        sleep_channels[i] = NULL;
        sleep_deadlines[i] = 0;
        sleep_timed[i] = false;
        p->state = RUNNABLE;
        int result = runqueue_push(&ready_queue, p);
        if (result != 0)
            panic("proc_wakeup: failed to enqueue sleeping process");
    }

    if (proc_ready_validate_locked() != 0)
        panic("proc_wakeup: scheduler invariant invalid after wakeup");
    spin_unlock(&table_lock);
}

size_t proc_snapshot(struct procinfo_v1 *dst, size_t cap)
{
    require_initialized();
    if (cap == 0)
        return 0;
    if (dst == NULL)
        panic("proc_snapshot: null kernel destination");
    spin_lock(&table_lock);
    size_t n = 0;
    for (size_t i = 0; i < NPROC && n < cap; i++) {
        struct proc *p = &proc_table[i];
        if (p->state == UNUSED)
            continue;
        struct procinfo_v1 *out = &dst[n++];
        volatile unsigned char *raw = (volatile unsigned char *)out;
        for (size_t b = 0; b < sizeof(*out); b++)
            raw[b] = 0;
        out->version = UAPI_VERSION;
        out->pid = p->pid;
        out->ppid = p->parent ? p->parent->pid : 0;
        out->state = (uint32_t)p->state;
        out->user_ticks = p->user_ticks;
        out->context_switches = p->context_switches;
#if defined(B_USER_BYTES) || defined(B4_A_USER_BYTES)
        /* Single hart: table_lock masks IRQs for the entire walk. During
         * EMBRYO rollback as_destroy can run while the binding is still
         * registered. Busy slots must never be dereferenced here. */
        if (!stacks[i].busy && p->aspace)
            out->user_bytes = as_user_bytes(p->aspace);
#endif
        for (size_t c = 0; c + 1 < sizeof(out->name) && p->name[c]; c++)
            out->name[c] = p->name[c];
    }
    spin_unlock(&table_lock);
    return n;
}
