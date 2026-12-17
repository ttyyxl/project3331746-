/* HOST TEST STUBS ONLY. Never link these into a RISC-V kernel. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _MSC_VER
/* The Windows CRT assigns different numbers. Use the kernel ABI here. */
#undef ENAMETOOLONG
#undef ENOSYS
#undef ENOTEMPTY
#undef EOVERFLOW
#undef ENOTSUP
#undef ETIMEDOUT
#endif
#include <uapi/errno.h>
#include <kernel/arch.h>
#include <kernel/mm.h>
#include <kernel/panic.h>
#include <kernel/proc.h>
#include <kernel/uart.h>

#ifdef _MSC_VER
__declspec(align(4096))
#else
_Alignas(4096)
#endif
static unsigned char pool[NPROC + 2][4096];
static bool used[NPROC + 2];
static unsigned locks_held;
static uint64_t host_sstatus = ARCH_SSTATUS_SIE;
static uint64_t outer_irq_flags;
static void (*host_idle_wait_hook)(void);
static unsigned host_idle_wait_calls;

/* Exposed to filesystem reference stubs to assert puts never run under locks. */
bool host_spinlocks_held(void)
{
    return locks_held != 0;
}

_Noreturn void panic(const char *msg)
{
    fprintf(stderr, "PANIC: %s\n", msg);
    exit(90);
}

void uart_puts(const char *msg) { fputs(msg, stdout); }

void spin_init(struct spinlock *lk, const char *name)
{
    lk->locked = 0;
    lk->name = name;
}
void spin_lock(struct spinlock *lk)
{
    uint64_t flags = arch_irq_save();
    if (locks_held == 0)
        outer_irq_flags = flags;
    else if ((flags & ARCH_SSTATUS_SIE) != 0)
        panic("HOST SIE enabled inside nested lock");
    if (lk->locked) panic("HOST recursive lock");
    lk->locked = 1;
    locks_held++;
}
void spin_unlock(struct spinlock *lk)
{
    uint64_t flags = arch_irq_save();
    if ((flags & ARCH_SSTATUS_SIE) != 0 && locks_held != 0)
        panic("HOST unlock with SIE enabled");
    if (!lk->locked || !locks_held) panic("HOST invalid unlock");
    lk->locked = 0;
    locks_held--;
    if (locks_held == 0)
        arch_irq_restore(outer_irq_flags);
}
bool spin_holding(struct spinlock *lk)
{
    if (lk == NULL) panic("HOST spin_holding null lock");
    uint64_t flags = arch_irq_save();
    bool held = locks_held != 0 && lk->locked != 0;
    arch_irq_restore(flags);
    return held;
}

void spin_unlock_pair_for_sched(struct spinlock *condition,
                                struct spinlock *guard)
{
    uint64_t flags = arch_irq_save();
    if (condition == NULL || guard == NULL || condition == guard ||
        (flags & ARCH_SSTATUS_SIE) != 0 || locks_held != 2 ||
        (outer_irq_flags & ARCH_SSTATUS_SIE) != 0 ||
        !condition->locked || !guard->locked)
        panic("HOST invalid scheduler lock-pair release");
    condition->locked = 0;
    guard->locked = 0;
    locks_held = 0;
    outer_irq_flags = 0;
    /* Keep SIE disabled across the simulated handoff. */
}

uint64_t arch_irq_save(void)
{
    uint64_t flags = host_sstatus & ARCH_SSTATUS_SIE;
    host_sstatus &= ~ARCH_SSTATUS_SIE;
    return flags;
}

void arch_irq_restore(uint64_t flags)
{
    if ((flags & ARCH_SSTATUS_SIE) != 0)
        host_sstatus |= ARCH_SSTATUS_SIE;
    else
        host_sstatus &= ~ARCH_SSTATUS_SIE;
}


/* Host-only architecture handoff hook. Existing host tests never set it;
 * scheduler-specific tests install a longjmp probe. It is not a CPU switch. */
typedef void (*host_context_switch_hook_fn)(struct context *old,
                                            const struct context *next);
static host_context_switch_hook_fn host_context_switch_hook;

void host_set_context_switch_hook(host_context_switch_hook_fn hook)
{
    host_context_switch_hook = hook;
}

void arch_context_switch(struct context *old, const struct context *next)
{
    if (host_context_switch_hook == NULL)
        panic("HOST unexpected arch_context_switch");
    host_context_switch_hook(old, next);
}

void host_set_idle_wait_hook(void (*hook)(void))
{
    host_idle_wait_hook = hook;
    host_idle_wait_calls = 0;
}

void proc_host_idle_wait(void)
{
    if (host_idle_wait_hook == NULL)
        panic("HOST unexpected idle wait");
    host_idle_wait_calls++;
    host_idle_wait_hook();
}

unsigned host_idle_wait_count(void)
{
    return host_idle_wait_calls;
}

void spin_assert_schedulable(void)
{
    uint64_t flags = arch_irq_save();
    if ((flags & ARCH_SSTATUS_SIE) != 0)
        panic("HOST scheduler entered with SIE enabled");
    if (locks_held != 0)
        panic("HOST scheduler entered while holding spinlock");
    arch_irq_restore(flags);
}

void page_init(uint64_t dtb) { (void)dtb; }
void *page_alloc(void)
{
    if (locks_held) panic("HOST allocator called under table lock");
    for (size_t i = 0; i < NPROC + 2; i++) {
        if (used[i]) continue;
        used[i] = true;
        for (size_t b = 0; b < 4096; b++) pool[i][b] = 0;
        return pool[i];
    }
    return NULL;
}
void page_free(void *p)
{
    if (locks_held) panic("HOST free called under table lock");
    for (size_t i = 0; i < NPROC + 2; i++) {
        if (p != pool[i]) continue;
        if (!used[i]) panic("HOST double free");
        used[i] = false;
        return;
    }
    panic("HOST foreign free");
}
uint64_t page_free_count(void)
{
    uint64_t n = 0;
    for (size_t i = 0; i < NPROC + 2; i++) if (!used[i]) n++;
    return n;
}

/* Host-only opaque aspace test doubles for B's ownership/binding tests. */
struct host_test_aspace_storage {
    struct trapframe tf;
    bool active;
};
static struct host_test_aspace_storage host_aspaces[NPROC * 2];
static bool host_clone_fail;
static bool fail_binding;
static struct aspace *unavailable_tf;
void host_fail_next_clone_binding(void) { fail_binding = true; }
static int host_copyout_forced_result;
static int32_t host_user_status;
static unsigned host_aspace_destroy_count;

static struct host_test_aspace_storage *host_find_aspace(struct aspace *as)
{
    for (size_t i = 0; i < NPROC * 2; i++)
        if (as == (struct aspace *)&host_aspaces[i])
            return &host_aspaces[i];
    return NULL;
}

struct aspace *host_test_aspace_create(void)
{
    for (size_t i = 0; i < NPROC * 2; i++) {
        if (host_aspaces[i].active)
            continue;
        host_aspaces[i].active = true;
        return (struct aspace *)&host_aspaces[i];
    }
    panic("HOST aspace table exhausted");
}

struct trapframe *as_trapframe(struct aspace *as)
{
    struct host_test_aspace_storage *storage = host_find_aspace(as);
    if (storage == NULL || !storage->active)
        return NULL;
    if (as == unavailable_tf) {
        unavailable_tf = NULL;
        return NULL;
    }
    return &storage->tf;
}

void as_destroy(struct aspace *as)
{
    struct host_test_aspace_storage *storage = host_find_aspace(as);
    if (storage == NULL || !storage->active)
        panic("HOST invalid/double aspace destroy");
    storage->active = false;
    host_aspace_destroy_count++;
}

unsigned host_test_aspace_destroy_count(void)
{
    return host_aspace_destroy_count;
}


/* Host-only A2 as_clone/copyout doubles; never linked into a production kernel. */
int as_clone(struct aspace *src, struct aspace **out)
{
    if (out == NULL)
        return -EINVAL;
    *out = NULL;
    struct host_test_aspace_storage *source = host_find_aspace(src);
    if (source == NULL || !source->active)
        return -EINVAL;
    if (host_clone_fail)
        return -ENOMEM;

    struct aspace *copy = host_test_aspace_create();
    struct host_test_aspace_storage *target = host_find_aspace(copy);
    if (target == NULL)
        panic("HOST clone target missing");

    memset(&target->tf, 0, sizeof(target->tf));
    target->tf.epc = source->tf.epc;
    size_t offset = offsetof(struct trapframe, ra);
    memcpy((unsigned char *)&target->tf + offset,
           (const unsigned char *)&source->tf + offset,
           sizeof(struct trapframe) - offset);
    if (fail_binding) {
        unavailable_tf = copy;
        fail_binding = false;
    }
    *out = copy;
    return 0;
}

void host_set_as_clone_failure(bool fail)
{
    host_clone_fail = fail;
}

int copyout(struct aspace *as, uint64_t dst, const void *src, size_t len)
{
    struct host_test_aspace_storage *storage = host_find_aspace(as);
    if (locks_held) panic("HOST copyout under spinlock");
    if (host_copyout_forced_result != 0)
        return host_copyout_forced_result;
    if (storage == NULL || !storage->active || src == NULL ||
        dst != UINT64_C(0x1000) || len != sizeof(host_user_status))
        return -EFAULT;
    memcpy(&host_user_status, src, sizeof(host_user_status));
    return 0;
}

void host_set_copyout_result(int result)
{
    host_copyout_forced_result = result;
}

int32_t host_get_user_status(void)
{
    return host_user_status;
}

_Noreturn void arch_user_return(struct proc *p)
{
    (void)p;
    panic("HOST arch_user_return stub must never execute");
}
