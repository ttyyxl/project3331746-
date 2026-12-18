/* Host-only direct tests of the real kernel/syscall.c dispatcher. */
#include <kernel/panic.h>
#include <kernel/proc.h>

#include <setjmp.h>
#include <stdbool.h>
#include <stdint.h>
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
#ifdef _MSC_VER
#undef SYS_OPEN
#endif
#include <kernel/syscall.h>

static jmp_buf panic_env;
static int panic_armed;
static char panic_message[160];
static struct proc fake_proc;
static struct proc *current_proc;
static int32_t observed_exit_status;
static int32_t fork_result;
static int32_t wait_result;
static uint64_t wait_user_status;
static struct procinfo_v1 records[NPROC];
static struct meminfo_v1 memory_record;
static int pages;
void *page_alloc(void) { ++pages; return records; }
void page_free(void *p) { if (p != records) abort(); --pages; }
size_t proc_snapshot(struct procinfo_v1 *out, size_t cap)
{
    if (out != records || cap > NPROC) abort();
    return cap;
}
int copyout(struct aspace *as, uint64_t dst, const void *src, size_t len)
{
    if (as != fake_proc.aspace) abort();
    if (src == records && len == sizeof(records))
        return dst == 4096 ? 0 : -EFAULT;
    if (len == sizeof(memory_record)) {
        memory_record = *(const struct meminfo_v1 *)src;
        return dst == 8192 ? 0 : -EFAULT;
    }
    abort();
}
void mem_stats(struct meminfo_v1 *out)
{
    *out = (struct meminfo_v1){
        .version = UAPI_VERSION, .size = sizeof(*out),
        .total_pages = 100, .free_pages = 60,
        .allocated_pages = 40, .alloc_failures = 2,
    };
    memory_record = *out;
}
static uint64_t sleep_arg;
int proc_sleep_ticks(uint64_t ticks) { sleep_arg = ticks; return -EOVERFLOW; }

static int resize_result;
static int64_t resize_delta;
static uint64_t resize_old_brk;
static struct aspace *resize_aspace;
struct aspace *proc_aspace(struct proc *p)
{
    return p == &fake_proc ? p->aspace : NULL;
}
int as_resize_heap(struct aspace *as, int64_t delta, uint64_t *old_brk)
{
    if (old_brk == NULL)
        abort();
    resize_aspace = as;
    resize_delta = delta;
    *old_brk = resize_old_brk;
    return resize_result;
}

_Noreturn void panic(const char *message)
{
    (void)snprintf(panic_message, sizeof(panic_message), "%s",
                   message != NULL ? message : "(null)");
    if (panic_armed)
        longjmp(panic_env, 1);
    (void)fprintf(stderr, "PANIC: %s\n", panic_message);
    exit(90);
}

struct proc *proc_current(void) { return current_proc; }
pid_t proc_pid(struct proc *p)
{
    if (p != &fake_proc)
        panic("HOST proc_pid: unexpected process");
    return 42;
}
uint64_t proc_uptime_ticks(void) { return UINT64_C(0x123456789abcdef0); }
int proc_fork(void) { return fork_result; }
int proc_wait(uint64_t user_status)
{
    wait_user_status = user_status;
    return wait_result;
}
_Noreturn void proc_exit(int32_t status)
{
    observed_exit_status = status;
    panic("HOST proc_exit invoked");
}

static void require(bool condition, const char *message)
{
    if (!condition) {
        (void)fprintf(stderr, "FAIL: %s\n", message);
        exit(1);
    }
}

static void fill_trapframe(struct trapframe *tf, uint64_t number)
{
    uint64_t *words = (uint64_t *)tf;
    for (size_t i = 0; i < sizeof(*tf) / sizeof(*words); i++)
        words[i] = UINT64_C(0xabc0000000000000) + i * UINT64_C(0x10101);
    tf->a7 = number;
}

static void dispatch_and_check(uint64_t number, uint64_t expected_a0)
{
    struct trapframe tf;
    uint64_t before[sizeof(tf) / sizeof(uint64_t)];
    fill_trapframe(&tf, number);
    uint64_t *words = (uint64_t *)&tf;
    for (size_t i = 0; i < sizeof(tf) / sizeof(uint64_t); i++)
        before[i] = words[i];

    syscall_dispatch(&tf);
    require(tf.a0 == expected_a0, "syscall return value");
    for (size_t i = 0; i < sizeof(tf) / sizeof(uint64_t); i++) {
        if (i == offsetof(struct trapframe, a0) / sizeof(uint64_t))
            continue;
        require(words[i] == before[i], "dispatcher changed non-a0 trapframe field");
    }
}

int main(void)
{
    current_proc = NULL;
    dispatch_and_check(0, (uint64_t)(int64_t)-ENOSYS);
    dispatch_and_check(23, (uint64_t)(int64_t)-ENOSYS);
    dispatch_and_check(UINT64_MAX, (uint64_t)(int64_t)-ENOSYS);

    for (uint64_t nr = SYS_FORK; nr <= SYS_FSSTAT; nr++) {
        if (nr == SYS_EXIT || nr == SYS_FORK || nr == SYS_WAIT ||
            nr == SYS_PS || nr == SYS_SLEEP || nr == SYS_GETPID ||
            nr == SYS_UPTIME || nr == SYS_SBRK || nr == SYS_MEMINFO)
            continue;
        dispatch_and_check(nr, (uint64_t)(int64_t)-ENOSYS);
    }

    dispatch_and_check(SYS_GETPID, (uint64_t)(int64_t)-EAGAIN);
    struct trapframe sbrk_no_proc;
    fill_trapframe(&sbrk_no_proc, SYS_SBRK);
    sbrk_no_proc.a0 = 16;
    syscall_dispatch(&sbrk_no_proc);
    require((int64_t)sbrk_no_proc.a0 == -EAGAIN,
            "sbrk rejects missing current process");

    fork_result = 73;
    struct trapframe sleep_tf;
    fill_trapframe(&sleep_tf, SYS_SLEEP);
    sleep_tf.a0 = UINT64_MAX;
    uint64_t saved_epc = sleep_tf.epc;
    syscall_dispatch(&sleep_tf);
    require(sleep_arg == UINT64_MAX && (int64_t)sleep_tf.a0 == -EOVERFLOW &&
            sleep_tf.epc == saved_epc, "sleep forwards ticks and preserves EPC");
    dispatch_and_check(SYS_FORK, 73);
    wait_result = 74;
    wait_user_status = 0;
    struct trapframe wait_tf;
    fill_trapframe(&wait_tf, SYS_WAIT);
    wait_tf.a0 = UINT64_C(0x12345000);
    syscall_dispatch(&wait_tf);
    require((int64_t)wait_tf.a0 == 74 && wait_user_status == UINT64_C(0x12345000),
            "SYS_WAIT forwards user status pointer and return value");
    current_proc = &fake_proc;
    struct trapframe sbrk_tf;
    fake_proc.aspace = NULL;
    fill_trapframe(&sbrk_tf, SYS_SBRK);
    sbrk_tf.a0 = 16;
    syscall_dispatch(&sbrk_tf);
    require((int64_t)sbrk_tf.a0 == -EINVAL,
            "sbrk rejects process without address space");

    fake_proc.aspace = (struct aspace *)(uintptr_t)1;
    resize_result = 0;
    resize_delta = 0;
    resize_old_brk = UINT64_C(0x4000);
    fill_trapframe(&sbrk_tf, SYS_SBRK);
    sbrk_tf.a0 = (uint64_t)(int64_t)-32;
    syscall_dispatch(&sbrk_tf);
    require((int64_t)sbrk_tf.a0 == INT64_C(0x4000) &&
            resize_aspace == fake_proc.aspace && resize_delta == -32,
            "sbrk forwards signed delta and returns previous break");

    resize_result = -ENOMEM;
    fill_trapframe(&sbrk_tf, SYS_SBRK);
    sbrk_tf.a0 = UINT64_C(0x1000);
    syscall_dispatch(&sbrk_tf);
    require((int64_t)sbrk_tf.a0 == -ENOMEM &&
            resize_delta == 0x1000,
            "sbrk preserves negative errno");

    dispatch_and_check(SYS_GETPID, 42);
    struct trapframe mem;
    fill_trapframe(&mem, SYS_MEMINFO);
    mem.a0 = 8192;
    syscall_dispatch(&mem);
    require(mem.a0 == 0 && memory_record.version == UAPI_VERSION &&
            memory_record.total_pages == 100 &&
            memory_record.free_pages == 60 &&
            memory_record.allocated_pages == 40,
            "SYS_MEMINFO copies allocator snapshot to user address");
    mem.a0 = 4096;
    syscall_dispatch(&mem);
    require((int64_t)mem.a0 == -EFAULT,
            "SYS_MEMINFO propagates copyout fault");

    struct trapframe ps;
    fill_trapframe(&ps, SYS_PS);
    ps.a0 = 4096;
    ps.a1 = UINT64_MAX;
    syscall_dispatch(&ps);
    require((int64_t)ps.a0 == -EOVERFLOW && !pages, "PS byte count overflow");
    ps.a0 = 4096;
    ps.a1 = NPROC + 1;
    syscall_dispatch(&ps);
    require(ps.a0 == NPROC && !pages, "bounded PS and scratch release");
    ps.a0 = 0;
    syscall_dispatch(&ps);
    require((int64_t)ps.a0 == -EFAULT && !pages, "PS fault releases scratch");
    ps.a0 = UINT64_C(0xdeadbeef);
    ps.a1 = 0;
    syscall_dispatch(&ps);
    require(ps.a0 == 0 && !pages,
            "zero-capacity PS does not allocate or touch user memory");

    current_proc = NULL;
    fill_trapframe(&mem, SYS_MEMINFO);
    mem.a0 = 8192;
    syscall_dispatch(&mem);
    require((int64_t)mem.a0 == -EINVAL,
            "SYS_MEMINFO rejects missing current process");
    fill_trapframe(&ps, SYS_PS);
    ps.a0 = 4096;
    ps.a1 = 1;
    syscall_dispatch(&ps);
    require((int64_t)ps.a0 == -EINVAL && !pages,
            "SYS_PS rejects missing current process before allocation");

    current_proc = &fake_proc;
    struct aspace *saved_aspace = fake_proc.aspace;
    fake_proc.aspace = NULL;
    fill_trapframe(&mem, SYS_MEMINFO);
    mem.a0 = 8192;
    syscall_dispatch(&mem);
    require((int64_t)mem.a0 == -EINVAL,
            "SYS_MEMINFO rejects process without address space");
    fill_trapframe(&ps, SYS_PS);
    ps.a0 = 4096;
    ps.a1 = 1;
    syscall_dispatch(&ps);
    require((int64_t)ps.a0 == -EINVAL && !pages,
            "SYS_PS rejects process without address space before allocation");
    fake_proc.aspace = saved_aspace;

    current_proc = NULL;
    dispatch_and_check(SYS_UPTIME, UINT64_C(0x123456789abcdef0));

    struct trapframe exit_tf;
    fill_trapframe(&exit_tf, SYS_EXIT);
    exit_tf.a0 = (uint64_t)(int64_t)-7; /* RV64 ABI sign-extends int32_t */
    observed_exit_status = 0;
    panic_armed = 1;
    if (setjmp(panic_env) == 0) {
        syscall_dispatch(&exit_tf);
        panic_armed = 0;
        (void)fprintf(stderr, "FAIL: SYS_EXIT returned\n");
        return 1;
    }
    panic_armed = 0;
    require(observed_exit_status == -7, "SYS_EXIT status truncation/sign");
    require(strcmp(panic_message, "HOST proc_exit invoked") == 0,
            "SYS_EXIT called proc_exit");

    panic_armed = 1;
    if (setjmp(panic_env) == 0) {
        syscall_dispatch(NULL);
        panic_armed = 0;
        (void)fprintf(stderr, "FAIL: NULL trapframe returned\n");
        return 1;
    }
    panic_armed = 0;
    require(strcmp(panic_message, "syscall_dispatch: null trapframe") == 0,
            "NULL trapframe diagnostic");

    (void)puts("SYSCALL_HOST_SELFTEST: PASS");
    return 0;
}
