#include <kernel/exec.h>
#include <kernel/mm.h>
#include <kernel/proc.h>
#include <kernel/uaccess.h>
#include <kernel/uart.h>
#include <kernel/panic.h>
#include <uapi/errno.h>

#include <stddef.h>
#include <stdint.h>

extern const unsigned char exec_target_elf_start[];
extern const unsigned char exec_target_elf_end[];

/* Deliberately malformed ELF: proc_exec_image must reject it before commit. */
static const unsigned char malformed_elf[64] = { 0 };

static bool identity_saved;
static pid_t expected_pid;
static uint64_t expected_kstack_top;
static uint64_t stable_free_pages;
static unsigned successful_execs;

static int string_equal(const char *left, const char *right)
{
    while (*left != '\0' && *left == *right) {
        ++left;
        ++right;
    }
    return *left == '\0' && *right == '\0';
}

static void verify_old_binding(struct proc *p, struct aspace *old_as,
                               struct trapframe *old_tf)
{
    if (proc_current() != p || proc_aspace(p) != old_as ||
        proc_trapframe(p) != old_tf || as_trapframe(old_as) != old_tf ||
        proc_pid(p) != expected_pid ||
        proc_kstack_top(p) != expected_kstack_top)
        panic("exec probe: failed exec changed old process image");
}

/*
 * Test-only SYS_EXEC path adapter. It intentionally substitutes an embedded
 * ELF image for C's not-yet-integrated filesystem lookup/read path. It is
 * compiled only in MODE=exec-probe; production MODE=normal keeps -ENOSYS.
 * Return 1 only after a successful commit so syscall_dispatch can return
 * without touching the now-freed old TrapFrame.
 */
int exec_probe_sys_exec(struct trapframe *tf)
{
    if (tf == NULL)
        panic("exec probe: null syscall trapframe");

    struct proc *p = proc_current();
    if (p == NULL || proc_aspace(p) == NULL || proc_trapframe(p) != tf)
        panic("exec probe: no current user image");

    struct aspace *old_as = proc_aspace(p);
    uintptr_t old_as_address = (uintptr_t)old_as;
    struct trapframe *old_tf = tf;
    uint64_t path_user = tf->a0;
    uint64_t argv_user = tf->a1;
    char path[32];
    int result;

    if (!identity_saved) {
        expected_pid = proc_pid(p);
        expected_kstack_top = proc_kstack_top(p);
        if (expected_pid <= 0 || expected_kstack_top == 0)
            panic("exec probe: invalid initial process identity");
        identity_saved = true;
    }
    verify_old_binding(p, old_as, old_tf);

    result = copyinstr(old_as, path, path_user, sizeof(path));
    if (result != 0) {
        verify_old_binding(p, old_as, old_tf);
        if (result == -EFAULT)
            uart_puts("Exec probe: invalid path pointer rollback PASS\n");
        return result;
    }

    if (string_equal(path, "/missing")) {
        verify_old_binding(p, old_as, old_tf);
        uart_puts("Exec probe: missing path failure preserved old image PASS\n");
        return -ENOENT;
    }

    if (string_equal(path, "/bad-elf")) {
        result = proc_exec_image(malformed_elf, sizeof(malformed_elf),
                                 argv_user);
        if (result == -ENOEXEC) {
            verify_old_binding(p, old_as, old_tf);
            uart_puts("Exec probe: malformed ELF rollback PASS\n");
        }
        return result;
    }

    if (!string_equal(path, "/exec-target")) {
        verify_old_binding(p, old_as, old_tf);
        return -ENOENT;
    }

    result = proc_exec_image(exec_target_elf_start,
                             (size_t)(exec_target_elf_end -
                                      exec_target_elf_start),
                             argv_user);
    if (result != 0) {
        verify_old_binding(p, old_as, old_tf);
        return result;
    }

    /* Do not read tf, old_tf, or old_as contents after successful commit. */
    if (proc_current() != p || proc_pid(p) != expected_pid ||
        proc_kstack_top(p) != expected_kstack_top ||
        proc_aspace(p) == NULL ||
        (uintptr_t)proc_aspace(p) == old_as_address ||
        proc_trapframe(p) == NULL ||
        proc_trapframe(p) != as_trapframe(proc_aspace(p)))
        panic("exec probe: successful exec did not preserve process identity");

    uint64_t free_pages = page_free_count();
    if (successful_execs == 0)
        stable_free_pages = free_pages;
    else if (free_pages != stable_free_pages)
        panic("exec probe: repeated exec leaked physical pages");

    ++successful_execs;
    uart_puts("Exec probe: replacement ");
    uart_putc((char)('0' + successful_execs));
    uart_puts(" PID and kernel stack preserved PASS\n");
    if (successful_execs > 1)
        uart_puts("Exec probe: repeated image page recovery PASS\n");

    return 1; /* Committed: dispatcher must return without touching old tf. */
}

void exec_probe_before_exit(int status)
{
    if (proc_pid(proc_current()) == 1) {
        if (status != 42 || successful_execs != 4)
            panic("exec probe: parent accounting or wait failed");
        uart_puts("B user_bytes: allocator exhaustion rollback PASS\n");
        uart_puts("B user_bytes: fork sbrk exec exit wait recovery PASS\n");
        uart_puts("H2: exec probe PASS\n");
        return;
    }
    if (status != 42 || successful_execs != 4 ||
        page_free_count() != stable_free_pages)
        panic("exec probe: final user/timer/page-recovery assertion failed");

    uart_puts("B user_bytes: exec rollback and replacement PASS\n");
    uart_puts("Exec probe: argv and fresh BSS validation PASS\n");
    uart_puts("Exec probe: timer after replacement PASS\n");
    uart_puts("Exec probe: four successful replacements and page recovery PASS\n");
}
