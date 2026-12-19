#include <stdint.h>
#include <ulib.h>
#include <uapi/syscall.h>

static volatile uint64_t bss_marker;

static long syscall0(long number)
{
    register long a0 __asm__("a0") = 0;
    register long a7 __asm__("a7") = number;
    __asm__ volatile("ecall" : "+r"(a0) : "r"(a7) : "memory");
    return a0;
}

static long syscall1(long number, uintptr_t arg0)
{
    register long a0 __asm__("a0") = (long)arg0;
    register long a7 __asm__("a7") = number;
    __asm__ volatile("ecall" : "+r"(a0) : "r"(a7) : "memory");
    return a0;
}

static long syscall2(long number, uintptr_t arg0, uintptr_t arg1)
{
    register long a0 __asm__("a0") = (long)arg0;
    register long a1 __asm__("a1") = (long)arg1;
    register long a7 __asm__("a7") = number;
    __asm__ volatile("ecall" : "+r"(a0) : "r"(a1), "r"(a7) : "memory");
    return a0;
}

static int equal(const char *left, const char *right)
{
    while (*left != '\0' && *left == *right) {
        ++left;
        ++right;
    }
    return *left == '\0' && *right == '\0';
}

int main(int argc, char **argv)
{
    if (bss_marker != 0)
        return 71;
    bss_marker = UINT64_C(0x4558454350524f42);

    if (argc != 3 || argv == 0 || argv[0] == 0 || argv[1] == 0 ||
        argv[2] == 0 || argv[3] != 0 ||
        !equal(argv[0], "exec-target") || !equal(argv[2], "hello") ||
        argv[1][0] < '0' || argv[1][0] > '3' || argv[1][1] != '\0')
        return 72;

    long pid = syscall0(SYS_GETPID);
    struct procinfo_v1 rows[2];
    if (ps(rows, 2) != 2 || rows[1].pid != pid ||
        rows[1].user_bytes != 6 * 4096 || rows[0].user_bytes != 6 * 4096)
        return 78;
    if (pid <= 0)
        return 73;

    if (argv[1][0] != '0') {
        char next_count[] = { (char)(argv[1][0] - 1), '\0' };
        char *next_argv[] = { "exec-target", next_count, "hello", 0 };
        (void)syscall2(SYS_EXEC, (uintptr_t)"/exec-target",
                       (uintptr_t)next_argv);
        return 74; /* A successful replacement never returns. */
    }

    if (syscall1(SYS_SLEEP, 3) != 0)
        return 75;
    if (syscall0(SYS_UPTIME) < 3)
        return 76;
    if (syscall0(SYS_GETPID) != pid)
        return 77;
    return 42;
}
