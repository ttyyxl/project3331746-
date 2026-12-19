#ifdef B_WORKLOAD
#include "workload.h"
#endif
#ifdef B_C_FS_MOUNT
#include <kernel/fd.h>
#ifdef B_FS_V1
#include <kernel/fs.h>
#endif
#endif
#include <kernel/mm.h>
#include <stddef.h>
#include <stdint.h>

#include <kernel/init.h>
#include <kernel/elf.h>
#include <kernel/arch.h>
#include <kernel/panic.h>
#include <kernel/uart.h>
#include <kernel/syscall.h>
#include <uapi/errno.h>

#include "proc_internal.h"
#include "boot_p4.h"

extern const unsigned char init_elf_start[], init_elf_end[];

static struct proc *boot_init;

static void decimal(int32_t value)
{
    char digits[11];
    uint32_t number = value < 0 ? (uint32_t)(-(int64_t)value) : (uint32_t)value;
    unsigned n = 0;

    if (value < 0)
        uart_putc('-');

    do {
        digits[n++] = (char)('0' + number % 10);
        number /= 10;
    } while (number);

    while (n)
        uart_putc(digits[--n]);
}

static void set_process_name(struct proc *p, const char *name)
{
    size_t i = 0;

    if (p == NULL || name == NULL)
        return;

    for (; i + 1 < sizeof(p->name) && name[i] != '\0'; ++i)
        p->name[i] = name[i];
    p->name[i] = '\0';
}

int init_spawn_image(const void *image, size_t length, struct proc **out)
{
    if (out == NULL)
        return -EINVAL;
    *out = NULL;

    struct proc *p = NULL;
    struct aspace *as = NULL;

    int error = proc_reserve_slot(&p);
    if (error != 0)
        return error;

    error = as_load_elf(image, length, &as);
    if (error != 0)
        goto release;

#ifdef B_WORKLOAD
    error = b_install_args(as);
    if (error) goto release;
#endif
    error = proc_bind_aspace(p, as);
    if (error != 0)
        goto release;

    /* Ownership of the address space has transferred to p. */
    as = NULL;

    error = proc_prepare_first_run(p, arch_user_return);
#ifdef B_C_FS_MOUNT
    if (!error) error = proc_init_cwd(p);
#ifdef B_FS_V1
    for (int i=0; !error && i<3; ++i) {
        struct file *f = NULL;
        error = file_new_console(i ? O_WRONLY : O_RDONLY, &f);
        if (!error) {
            int slot = fd_install(p, f);
            if (slot < 0 && f) file_put(f);
            if (slot != i) error = slot < 0 ? slot : -EIO;
        }
    }
#endif
#endif
    if (error == 0)
        error = proc_publish_runnable(p);

    if (error != 0) {
#ifdef B_C_FS_MOUNT
        fd_rollback(p);
#endif
        if (proc_unbind_aspace(p) != 0)
            panic("init rollback unbind");
        goto release;
    }

    *out = p;
    return 0;

release:
    if (as != NULL)
        as_destroy(as);
    proc_release_slot(p);
    return error;
}

int b_init_publish(void)
{
#ifdef H2_INIT_PROBE
    extern void init_loader_selftest(void);
    init_loader_selftest();
    extern uint64_t init_probe_baseline;
    init_probe_baseline = page_free_count();
#endif

#ifdef B_VERIFY
    extern uint64_t b_initial_pages;
    b_initial_pages = page_free_count();
#endif
    uintptr_t image_start = (uintptr_t)init_elf_start;
    uintptr_t image_end = (uintptr_t)init_elf_end;
    if (image_end <= image_start) return -ENOEXEC;
    int spawned = init_spawn_image((const void *)image_start,
                                   (size_t)(image_end - image_start),
                                   &boot_init);
    if (spawned != 0) return spawned;

#ifdef B_VERIFY
    extern void b_register_init(struct proc *);
    b_register_init(boot_init);
#endif
    set_process_name(boot_init, "init");
    uart_puts("Init: embedded ELF published\n");

#ifdef H2_INIT_PROBE
    extern void init_probe_track(struct proc *);
    init_probe_track(boot_init);
#endif
    return 0;
}

void init_boot_start(void)
{
#ifdef B_PROBE
    extern void b_probe_configure(void);
    b_probe_configure();
#endif
#ifdef B_WORKLOAD
    if (!b_scenario()) panic("missing workload configuration");
    /* Stop before any side effects. Only standalone ENOSYS diagnostics
     * may run without a storage provider. */
    if (b_recovery_only()) {
        b_finish(-ENOSYS);
        return;
    }
#if !defined(B_FS_V1) && !defined(B_PROBE)
    b_finish(-ENOSYS);
    return;
#endif
#endif
#ifdef B_FS_V1
    int mounted = fs_mount();
    if (mounted) {
#ifdef B_WORKLOAD
        b_finish(mounted);
#endif
        panic("V1 mount failed");
    }
#endif
    int rc = b_init_publish();
    if (rc) {
#ifdef B_WORKLOAD
        b_finish(rc);
#endif
        panic("cannot publish embedded init");
    }
}

void init_boot_ecall(struct proc *p, const struct trapframe *tf)
{
    if (p != boot_init || tf == NULL || tf->a7 != SYS_EXIT)
        return;

    uart_puts("Init: user exit status ");
    decimal((int32_t)tf->a0);
    uart_putc('\n');
}

void init_process_exit_trace(int32_t status)
{
    struct proc *p = proc_current();

    /* Restrict the P3-02 marker to the original init process. */
    if (p == NULL || p != boot_init || p->pid != 1)
        return;

#ifdef B_WORKLOAD
    /* Delay TRACE_END until FD/cwd teardown and scheduler reap. */
    return;
#endif
#ifdef B_FS_V1
    panic("disk init exited");
#endif
    if (status == 7) {
        /* P3-02 and all B production INIT checks are prerequisites for PASS. */
        uart_puts("P3-02: init exit status=7; user syscall probe PASS\n");
        uart_puts("P3-03-B01: user process runtime PASS\n");
        uart_puts("P3-03-B02: multi-process scheduling stress PASS\n");
        uart_puts("P3-03-B03: process capacity and orphan reaping PASS\n");
        uart_puts("P3-03-B07: meminfo syscall PASS\n");
#ifdef B_PHASE3
        static struct procinfo_v1 rows[2];
        struct meminfo_v1 mem;
        mem_stats(&mem);
        if (proc_snapshot(rows, 2) != 1 || rows[0].pid != p->pid ||
            rows[0].ppid || rows[0].state != RUNNING ||
            rows[0].version != UAPI_VERSION || !rows[0].context_switches ||
            rows[0].context_switches != p->context_switches ||
            rows[0].user_ticks != p->user_ticks ||
            mem.version != UAPI_VERSION || !mem.total_pages ||
            mem.free_pages > mem.total_pages ||
            mem.allocated_pages != mem.total_pages - mem.free_pages)
            panic("B09: snapshot/accounting mismatch");
        uart_puts("P3-03-B09: process snapshot accounting PASS\n");
#endif

    } else {
        uart_puts("P3-02: init exit status unexpected; user syscall probe FAIL\n");
        uart_puts("P3-03-B01: user process runtime FAIL\n");
        uart_puts("P3-03-B02: multi-process scheduling stress FAIL\n");
        uart_puts("P3-03-B03: process capacity and orphan reaping FAIL\n");
        uart_puts("P3-03-B07: meminfo syscall FAIL\n");
        uart_puts("P3-03-B09: process snapshot accounting FAIL\n");
        uart_puts("P3-03-B10: B-owned production runtime closure FAIL\n");
    }
}
