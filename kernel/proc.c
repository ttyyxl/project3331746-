#include <kernel/proc.h>
#include <kernel/arch.h>
#include <kernel/panic.h>
#include <kernel/mm.h>
#include <kernel/runqueue.h>
#include <uapi/errno.h>

#include "proc_internal.h"
#include "sync_internal.h"

/*
 * A-owned public API required for opaque address spaces:
 *   struct trapframe *as_trapframe(struct aspace *as);
 * The declaration is kept local until A publishes it in include/kernel/mm.h.
 * The returned pointer is borrowed and remains valid until as_destroy(as).
 */
extern struct trapframe *as_trapframe(struct aspace *as);

static struct proc proc_table[NPROC];
static struct proc *current_proc;
static struct context scheduler_context;
static bool scheduler_started;
static struct proc *exiting_proc;
static struct spinlock table_lock;
static struct runqueue ready_queue;
static void *sleep_channels[NPROC];
static uint64_t sleep_deadlines[NPROC];
static bool sleep_timed[NPROC];
static char timed_sleep_channel;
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
}

static void require_initialized(void)
{
    if (!initialized)
        panic("proc: initialization required");
}

/*
 * Every new process starts through this B-owned trampoline.  Its callback is
 * supplied by the creator; a user process passes A3's arch_user_return.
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
    if (runqueue_init(&ready_queue) != 0)
        panic("proc_init: ready queue initialization failed");
    for (size_t i = 0; i < NPROC; i++) {
        clear_slot(&proc_table[i]);
        sleep_channels[i] = NULL;
        sleep_deadlines[i] = 0;
        sleep_timed[i] = false;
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
    spin_unlock(&table_lock);
}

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

    old->state = RUNNABLE;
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
    stacks[slot_index(next)].ever_dispatched = true;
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

int proc_fork(void)
{
    /* Requires the still-unavailable complete user-context construction path. */
    return -ENOSYS;
}

int proc_wait(uint64_t user_status)
{
    (void)user_status;
    /* User-memory copyout and parent/child creation are not yet integrated. */
    return -ENOSYS;
}

/*
 * Called only by the scheduler continuation, after arch_context_switch has
 * moved execution off the exiting process's kernel stack. The ZOMBIE PCB is
 * retained for a future proc_wait; only B/A-owned execution resources are
 * reclaimed here. FD/cwd references remain attached until C's close/put API
 * is available and proc_wait can perform complete resource teardown.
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
    exiting_proc = NULL;
    spin_unlock(&table_lock);
}

_Noreturn void proc_exit(int32_t status)
{
    require_initialized();
    uint64_t irq_flags = arch_irq_save();
    (void)irq_flags;
    spin_assert_schedulable();

    if (!scheduler_started)
        panic("proc_exit: scheduler not started");

    spin_lock(&table_lock);
    struct proc *old = current_proc;
    size_t i = slot_index(old);
    if (old == NULL || i == NPROC || old->state != RUNNING ||
        exiting_proc != NULL || stacks[i].busy ||
        stacks[i].base == NULL || old->kstack != stacks[i].base)
        panic("proc_exit: no valid RUNNING process");

    if (proc_ready_validate_locked() != 0)
        panic("proc_exit: scheduler invariant invalid before exit");

    /* Reserve the PCB until the scheduler continuation reclaims its stack. */
    stacks[i].busy = true;
    old->state = ZOMBIE;
    old->exit_status = status;
    sleep_channels[i] = NULL;
    sleep_deadlines[i] = 0;
    sleep_timed[i] = false;
    current_proc = NULL;
    exiting_proc = old;

    if (proc_ready_validate_locked() != 0)
        panic("proc_exit: scheduler invariant invalid after exit");
    spin_unlock(&table_lock);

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
 * while the scheduler runs.
 *
 * The caller must have initialized the process table and published at least
 * one fully constructed process. Cooperative yield, sleep/wakeup, and
 * deferred exit-resource reclamation are handled by this scheduler loop.
 * Idle scheduling and timer-driven preemption remain unavailable; an empty
 * ready queue is diagnosed.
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

    scheduler_started = true;

    for (;;) {
        struct proc *next = NULL;
        spin_assert_schedulable();

        int result = proc_schedule_dispatch(&next);
        if (result == -EAGAIN)
            panic("proc_scheduler_start: no runnable process");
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
    if (from_user)
        panic("proc_tick: user execution unavailable in v0.1");

    spin_lock(&table_lock);
    if (boot_ticks == UINT64_MAX)
        panic("proc_tick: tick overflow");
    boot_ticks++;

    /* Timer delivery only changes process state; it never context-switches. */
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
    current_proc = NULL;
    if (proc_ready_validate_locked() != 0)
        panic("proc_sleep: scheduler invariant invalid after sleep");

    /*
     * Release condition then process-table lock without restoring SIE.  The
     * helper rejects additional nested locks and an SIE-enabled outer entry.
     * The scheduler resumes with no lock held and SIE still disabled.
     */
    spin_unlock_pair_for_sched(held, &table_lock);
    arch_context_switch(&old->context, &scheduler_context);

    /* Wakeup made old RUNNABLE; dispatch must have selected it before resume. */
    spin_lock(held);
    if (proc_current() != old || old->state != RUNNING ||
        sleep_channels[i] != NULL)
        panic("proc_sleep: resumed without wakeup/dispatch");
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
        out->user_bytes = p->user_bytes;
        for (size_t c = 0; c + 1 < sizeof(out->name) && p->name[c]; c++)
            out->name[c] = p->name[c];
    }
    spin_unlock(&table_lock);
    return n;
}
