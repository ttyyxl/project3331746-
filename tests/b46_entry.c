/* AB diagnostic only: run A's parser before any device or paging setup.
 * No disk attached. The normal route stops at handoff, and the workload
 * path exercises actual user ENOSYS syscalls. Never claim a V1 disk. */
#include "../kernel/workload_a.h"
#include "../kernel/workload.h"
#include <kernel/trace.h>
#include <kernel/uart.h>
#include <kernel/panic.h>
#include <uapi/errno.h>

static void finish(int status)
{
    if (status != (b_recovery_only() ? -ENOSYS : 1))
        panic("unexpected diagnostic completion");
    trace_end();
    uart_puts(b_recovery_only() ? "B46 recovery blocked\n" : "B46 workload failed\n");
}

void b_probe_configure(void)
{
    if (!b_scenario()) panic("missing boot dispatch");
}

extern void __real_kernel_main(unsigned long, unsigned long);
void __wrap_kernel_main(unsigned long hart, unsigned long dtb)
{
    struct boot_config config;
    int result = b_read_boot(&config, finish);
    if (!result) { uart_puts("B46 normal\n"); return; }
    if (result == -ENOTSUP) { uart_puts("B46 legacy\n"); return; }
    if (result == -EINVAL) { uart_puts("B46 invalid\n"); return; }
    if (result != 1) panic("unexpected boot status");
    uart_puts("B46 "); uart_puts(config.mode); uart_puts(" ");
    uart_puts(b_scenario()); uart_puts(" "); uart_puts(config.journal); uart_putc('\n');
    trace_begin(config.run_id,config.boot_id,B46_REV,0);
    __real_kernel_main(hart,dtb);
}
