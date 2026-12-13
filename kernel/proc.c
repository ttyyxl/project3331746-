#include <kernel/proc.h>
#include <kernel/panic.h>
#include <kernel/mm.h>
#include <uapi/errno.h>

#include "proc_internal.h"

/*
 * A-owned public API required for opaque address spaces:
 *   struct trapframe *as_trapframe(struct aspace *as);
 * The declaration is kept local until A publishes it in include/kernel/mm.h.
 * The returned pointer is borrowed and remains valid until as_destroy(as).
 */
extern struct trapframe *as_trapframe(struct aspace *as);

static struct proc proc_table[NPROC];
static struct proc *current_proc;
static struct spinlock table_lock;
static uint64_t next_pid;
static uint64_t boot_ticks;
static bool initialized;

/* B-private ownership records; never infer ownership from a caller's pointer.
 * busy prevents reuse/release while allocation or freeing runs outside lock. */
static struct {
    void *base;
    bool busy;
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
}

static void require_initialized(void)
{
    if (!initialized)
        panic("proc: initialization required");
}

void proc_init(void)
{
    if (initialized)
        panic("proc_init: already initialized");
    spin_init(&table_lock, "proc table");
    for (size_t i = 0; i < NPROC; i++) {
        clear_slot(&proc_table[i]);
        stacks[i].base = NULL;
        stacks[i].busy = false;
    }
    current_proc = NULL;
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
        spin_unlock(&table_lock);

        /* page_init must already have run. Do not nest allocator locks
         * under the table lock, even though A currently only masks IRQs. */
        void *stack = page_alloc();
        spin_lock(&table_lock);
        if (stack == NULL) {
            clear_slot(&proc_table[i]);
            stacks[i].busy = false;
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
        stacks[i].busy)
        panic("proc_release_slot: invalid reservation");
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
    spin_unlock(&table_lock);
}

struct proc *proc_current(void)
{
    return current_proc;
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
    /* TODO: v0.2 - allocate PID/kernel stack, clone aspace, dup fds/cwd. */
    return -ENOSYS;
}

int proc_wait(uint64_t user_status)
{
    (void)user_status;
    /* TODO: v0.2 - select a zombie child, copy status, reap. */
    return -ENOSYS;
}

_Noreturn void proc_exit(int32_t status)
{
    (void)status;
    /* TODO: v0.2 - release fds/cwd, publish ZOMBIE, wake parent. */
    panic("proc_exit: lifecycle unavailable in v0.1");
}

_Noreturn void proc_fault(int32_t reason)
{
    (void)reason;
    /* TODO: v0.2 - encode status as 0x100 + reason and terminate. */
    panic("proc_fault: user lifecycle unavailable in v0.1");
}

void proc_yield(void)
{
    panic("proc_yield: scheduler unavailable in v0.1");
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
    (void)ticks;
    /* TODO: v0.2 - sleep for ticks; sleep(0) must return 0. */
    return -ENOSYS;
}

void proc_sleep(void *chan, struct spinlock *held)
{
    (void)chan;
    (void)held;
    /* TODO: v0.2 - atomically publish SLEEPING, drop held, reacquire. */
    panic("proc_sleep: scheduler unavailable in v0.1");
}

void proc_wakeup(void *chan)
{
    (void)chan;
    panic("proc_wakeup: scheduler unavailable in v0.1");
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
