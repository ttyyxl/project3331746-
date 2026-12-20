/* User-mode workload for the BC-03 real RV64/QEMU lifecycle acceptance. */
#include <uapi/syscall.h>

static long syscall0(long number)
{
    register long a0 __asm__("a0") = 0;
    register long a7 __asm__("a7") = number;
    __asm__ volatile("ecall" : "+r"(a0) : "r"(a7) : "memory");
    return a0;
}

static long syscall1(long number, long arg0)
{
    register long a0 __asm__("a0") = arg0;
    register long a7 __asm__("a7") = number;
    __asm__ volatile("ecall" : "+r"(a0) : "r"(a7) : "memory");
    return a0;
}

static long user_fork(void)
{
    return syscall0(SYS_FORK);
}

static long user_wait(int *status)
{
    return syscall1(SYS_WAIT, (long)status);
}

static long user_sleep(long ticks)
{
    return syscall1(SYS_SLEEP, ticks);
}

int main(void)
{
    long child = user_fork();
    if (child < 0)
        return 90;
    if (child == 0)
        return 31;

    int status = -1;
    long waited = user_wait(&status);
    if (waited != child || status != 31)
        return 91;

    /* The parent exits before this child; the scheduler must reap it as orphan. */
    long orphan = user_fork();
    if (orphan < 0)
        return 92;
    if (orphan == 0) {
        if (user_sleep(3) < 0)
            return 93;
        return 42;
    }

    return 7;
}
