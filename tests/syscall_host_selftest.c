/* Host-only direct tests of the real kernel/syscall.c dispatcher. */
#include <kernel/panic.h>
#include <kernel/proc.h>
#include <kernel/syscall.h>
#include <uapi/errno.h>

#include <setjmp.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static jmp_buf panic_env;
static int panic_armed;
static char panic_message[160];
static struct proc fake_proc;
static struct proc *current_proc;
static int32_t observed_exit_status;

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
        if (nr == SYS_EXIT || nr == SYS_GETPID || nr == SYS_UPTIME)
            continue;
        dispatch_and_check(nr, (uint64_t)(int64_t)-ENOSYS);
    }

    dispatch_and_check(SYS_GETPID, (uint64_t)(int64_t)-EAGAIN);
    current_proc = &fake_proc;
    dispatch_and_check(SYS_GETPID, 42);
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
