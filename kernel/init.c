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

#ifdef B_C_FS
#include <kernel/fs.h>
#endif
#include "proc_internal.h"

extern const unsigned char init_elf_start[], init_elf_end[];

static struct proc *boot_init;
#ifdef UART_RX_VERIFY
#include <kernel/uart_rx.h>
static _Noreturn void uart_reader_probe(struct proc *p)
{
    unsigned char bytes[37];
    unsigned total = 0;
    uart_puts("UART probe: waiting for 600 bytes\n");
    while (total < 600) {
        unsigned want = 600 - total;
        if (want > sizeof bytes) want = sizeof bytes;
        int n = uart_read(bytes, want);
        if (n <= 0 || (unsigned)n > want)
            panic("UART probe read failed");
        for (int i = 0; i < n; ++i)
            if (bytes[i] != (unsigned char)('a' + (total + i) % 26))
                panic("UART probe byte mismatch");
        total += (unsigned)n;
        if (total % 100 == 0)
            uart_puts("UART probe: chunk received\n");
    }
    extern int uart_rx_verify_blocked(void);
    if (!uart_rx_verify_blocked())
        panic("UART probe insufficient sleep/resume coverage");
    uart_puts("UART probe: at least six sleep/resume cycles PASS\n");
    if (uart_rx_dropped() != 0)
        panic("UART probe unexpected software overflow");
    uart_puts("UART probe: 600 bytes ordered and reader resumed PASS\n");
    arch_user_return(p);
}
#endif

#ifdef CONSOLE_VERIFY
#include <kernel/console.h>
extern _Noreturn void console_verify_probe(struct proc *p);
#endif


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

    error = proc_bind_aspace(p, as);
    if (error != 0)
        goto release;

    /* Ownership of the address space has transferred to p. */
    as = NULL;

    #ifdef CONSOLE_VERIFY
    error = proc_prepare_first_run(p, console_verify_probe);
    #elif defined(UART_RX_VERIFY)
    error = proc_prepare_first_run(p, uart_reader_probe);
    #else
    error = proc_prepare_first_run(p, arch_user_return);
    #endif
#ifdef B_C_FS
    if (error == 0) {
        error = proc_init_cwd(p);
        if (error == 0)
            uart_puts("B/C FS: init cwd reference attached PASS\n");
    }
#endif
#ifdef BC03_RV64_TEST
    if (error == 0)
        bc03_rv64_prepare_init(p);
#endif
    if (error == 0)
        error = proc_publish_runnable(p);

    if (error != 0) {
#ifdef B_C_FS
        proc_drop_c_resources(p);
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

void init_boot_start(void)
{
#ifdef H2_INIT_PROBE
    extern void init_loader_selftest(void);
    init_loader_selftest();
    extern uint64_t init_probe_baseline;
    init_probe_baseline = page_free_count();
#endif

    uintptr_t image_start = (uintptr_t)init_elf_start;
    uintptr_t image_end = (uintptr_t)init_elf_end;
    if (image_end <= image_start)
        panic("cannot load empty embedded init ELF");

    if (init_spawn_image((const void *)image_start,
                         (size_t)(image_end - image_start),
                         &boot_init) != 0)
        panic("cannot load embedded init ELF");

    set_process_name(boot_init, "init");
    uart_puts("Init: embedded ELF published\n");

#ifdef H2_INIT_PROBE
    extern void init_probe_track(struct proc *);
    init_probe_track(boot_init);
#endif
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

    if (status == 7)
        uart_puts("P3-02: init exit status=7; user syscall probe PASS\n");
    else
        uart_puts("P3-02: init exit status unexpected; user syscall probe FAIL\n");
}
