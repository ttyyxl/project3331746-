#include <stddef.h>
#include <stdint.h>

#include <kernel/arch.h>
#include <kernel/elf.h>
#include <kernel/init.h>
#include <kernel/mm.h>
#include <kernel/panic.h>
#include <kernel/proc.h>
#include <kernel/uart.h>

#include "proc_internal.h"

extern const unsigned char _binary_init_elf_start[];
extern const unsigned char _binary_init_elf_end[];

static _Noreturn void enter_first_user_process(struct proc *p)
{
    arch_user_return(p);
}

static void set_process_name(struct proc *p, const char *name)
{
    size_t i = 0;
    for (; i < sizeof(p->name) - 1 && name[i] != '\0'; ++i)
        p->name[i] = name[i];
    p->name[i] = '\0';
}

static _Noreturn void boot_failure(const char *message)
{
    panic(message);
}

void init_boot_start(void)
{
    uintptr_t image_start = (uintptr_t)_binary_init_elf_start;
    uintptr_t image_end = (uintptr_t)_binary_init_elf_end;
    if (image_end <= image_start)
        boot_failure("init: embedded ELF is empty");

    size_t image_length = (size_t)(image_end - image_start);
    struct proc *p = NULL;
    struct aspace *as = NULL;
    int bound = 0;

    int result = proc_reserve_slot(&p);
    if (result != 0 || p == NULL)
        boot_failure("init: cannot reserve process slot");

    result = as_load_elf((const void *)image_start, image_length, &as);
    if (result != 0 || as == NULL)
        goto fail;

    result = proc_bind_aspace(p, as);
    if (result != 0)
        goto fail;
    bound = 1;
    as = NULL; /* Ownership transferred to the process. */

    set_process_name(p, "init");

    result = proc_prepare_first_run(p, enter_first_user_process);
    if (result != 0)
        goto fail;

    result = proc_publish_runnable(p);
    if (result != 0)
        goto fail;

    uart_puts("P3-02: embedded init ELF loaded\n");
    uart_puts("P3-02: initial user process published\n");
    return;

fail:
    if (bound) {
        if (proc_unbind_aspace(p) != 0)
            boot_failure("init: address-space rollback failed");
    } else if (as != NULL) {
        as_destroy(as);
    }

    proc_release_slot(p);
    boot_failure("init: initial user process construction failed");
}

void init_process_exit_trace(int32_t status)
{
    struct proc *p = proc_current();
    if (p == NULL || p->pid != 1)
        return;

    if (status == 7)
        uart_puts("P3-02: init exit status=7; user syscall probe PASS\n");
    else
        uart_puts("P3-02: init exit status unexpected; user syscall probe FAIL\n");
}
