#include <stdint.h>
#include <ulib.h>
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

    /* RX, RW and four stack pages. Exercise actual allocator exhaustion
     * on the 128 MiB test VM, not just a rejected virtual address. */
    struct procinfo_v1 rows[2];
    struct meminfo_v1 before, after;
    if (ps(rows, 2) != 1 || rows[0].user_bytes != 6 * 4096 ||
        meminfo(&before) || sbrk(160L << 20) != -ENOMEM ||
        meminfo(&after) || after.alloc_failures <= before.alloc_failures ||
        after.free_pages != before.free_pages || sbrk(0) != 0x3000 ||
        ps(rows, 2) != 1 || rows[0].user_bytes != 6 * 4096)
        return 15;
    pid_t child = fork();
    if (child < 0) return 16;
    if (child) {
        int status = 0;
        if (wait(&status) != child || status != 42 || ps(rows, 2) != 1 ||
            rows[0].user_bytes != 6 * 4096 || meminfo(&after) ||
            after.free_pages != before.free_pages)
            return 17;
        return 42;
    }
    char *failure_argv[] = { "exec-probe", 0 };

    if (user_exec((const char *)PROBE_UNMAPPED_USER_ADDR, failure_argv) != -EFAULT)
        return 10;
    if (user_exec("/missing", failure_argv) != -ENOENT)
        return 11;

    /* A valid image plus an unmapped argv vector must fail before commit. */
    if (user_exec("/exec-target",
                  (char *const *)PROBE_UNMAPPED_USER_ADDR) != -EFAULT)
        return 13;

    if (sbrk(4097) != 0x3000 || ps(rows, 2) != 2 ||
        rows[1].pid != getpid() || rows[1].user_bytes != 8 * 4096 ||
        user_exec("/bad-elf", failure_argv) != -ENOEXEC ||
        ps(rows, 2) != 2 || rows[1].user_bytes != 8 * 4096 ||
        rows[0].user_bytes != 6 * 4096)
        return 18;
    char *target_argv[] = { "exec-target", "3", "hello", 0 };
    (void)user_exec("/exec-target", target_argv);
    return 14; /* Successful exec never returns to this image. */
}
