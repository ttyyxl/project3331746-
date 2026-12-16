#include <kernel/init.h>
#include <kernel/elf.h>
#include <kernel/arch.h>
#include <kernel/panic.h>
#include <kernel/uart.h>
#include <kernel/syscall.h>
#include <uapi/errno.h>
#ifdef B_C_FS
#include <kernel/fs.h>
#endif
#include "proc_internal.h"
extern const unsigned char init_elf_start[], init_elf_end[];
static struct proc *boot_init;
static void decimal(int32_t value)
{
    char digits[11];
    uint32_t number = value < 0 ? (uint32_t)(-(int64_t)value) : (uint32_t)value;
    unsigned n = 0;
    if (value < 0) uart_putc('-');
    do { digits[n++] = (char)('0' + number % 10); number /= 10; } while (number);
    while (n) uart_putc(digits[--n]);
}
int init_spawn_image(const void *image, size_t length, struct proc **out)
{
    if (!out) return -EINVAL;
    *out = NULL;
    struct proc *p = NULL;
    struct aspace *as = NULL;
    int error = proc_reserve_slot(&p);
    if (error) return error;
    error = as_load_elf(image, length, &as);
    if (error) goto release;
    error = proc_bind_aspace(p, as);
    if (error) { as_destroy(as); goto release; }
    error = proc_prepare_first_run(p, arch_user_return);
#ifdef B_C_FS
    if (!error) {
        error = proc_init_cwd(p);
        if (!error)
            uart_puts("B/C FS: init cwd reference attached PASS\n");
    }
#endif
#ifdef BC03_RV64_TEST
    if (!error)
        bc03_rv64_prepare_init(p);
#endif
    if (!error) error = proc_publish_runnable(p);
    if (error) {
#ifdef B_C_FS
        /* Also releases test-attached or future FD entries before slot reuse. */
        proc_drop_c_resources(p);
#endif
        if (proc_unbind_aspace(p)) panic("init rollback unbind");
        goto release;
    }
    *out = p;
    return 0;
release:
    proc_release_slot(p);
    return error;
}
void init_boot_start(void)
{
#ifdef H2_INIT_PROBE
    extern void init_loader_selftest(void);
    init_loader_selftest();
#endif
#ifdef H2_INIT_PROBE
    extern uint64_t init_probe_baseline;
    init_probe_baseline = page_free_count();
#endif
    if (init_spawn_image(init_elf_start, init_elf_end - init_elf_start, &boot_init))
        panic("cannot load embedded init ELF");
    uart_puts("Init: embedded ELF published\n");
#ifdef H2_INIT_PROBE
    extern void init_probe_track(struct proc *);
    init_probe_track(boot_init);
#endif
}
void init_boot_ecall(struct proc *p, const struct trapframe *tf)
{
    if (p != boot_init || tf->a7 != SYS_EXIT) return;
    uart_puts("Init: user exit status ");
    decimal((int32_t)tf->a0);
    uart_putc('\n');
}
