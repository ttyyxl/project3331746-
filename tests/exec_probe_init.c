#include <stdint.h>
#include <uapi/errno.h>
#include <uapi/syscall.h>

/*
 * The probe ELF has:
 *   RX text at 0x1000
 *   RW BSS at 0x2000 (one 8-byte marker)
 *
 * as_heap_init() rounds the end of the last PT_LOAD up to 0x3000 but does
 * not map heap pages. The stack is near AS_USER_END. Therefore 0x3000 is
 * a valid user-range address that is intentionally unmapped for these
 * copyin/copyinstr failure checks.
 */
#define PROBE_UNMAPPED_USER_ADDR ((uintptr_t)0x3000)

static volatile uint64_t probe_bss_marker;

static long syscall2(long number, uintptr_t arg0, uintptr_t arg1)
{
    register long a0 __asm__("a0") = (long)arg0;
    register long a1 __asm__("a1") = (long)arg1;
    register long a7 __asm__("a7") = number;
    __asm__ volatile("ecall" : "+r"(a0) : "r"(a1), "r"(a7) : "memory");
    return a0;
}

static long user_exec(const char *path, char *const argv[])
{
    return syscall2(SYS_EXEC, (uintptr_t)path, (uintptr_t)argv);
}

int main(void)
{
    /* Keep a non-empty writable PT_LOAD/BSS segment in the probe init ELF. */
    probe_bss_marker = 1;
    if (probe_bss_marker != 1)
        return 9;

    char *failure_argv[] = { "exec-probe", 0 };

    if (user_exec((const char *)PROBE_UNMAPPED_USER_ADDR, failure_argv) != -EFAULT)
        return 10;
    if (user_exec("/missing", failure_argv) != -ENOENT)
        return 11;
    if (user_exec("/bad-elf", failure_argv) != -ENOEXEC)
        return 12;

    /* A valid image plus an unmapped argv vector must fail before commit. */
    if (user_exec("/exec-target",
                  (char *const *)PROBE_UNMAPPED_USER_ADDR) != -EFAULT)
        return 13;

    char *target_argv[] = { "exec-target", "3", "hello", 0 };
    (void)user_exec("/exec-target", target_argv);
    return 14; /* Successful exec never returns to this image. */
}
