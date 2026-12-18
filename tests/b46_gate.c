/* Direct B callback injection for negative tests only. No fw_cfg or trace API. */
#include "../kernel/workload.h"
#include <kernel/panic.h>
#include <kernel/uart.h>
#include <uapi/errno.h>

static unsigned ended;
static uint64_t unexpected_cursor(void) { panic("unexpected write cursor"); }
static void unexpected_event(const struct b_event *e)
{
    (void)e;
    panic("unexpected workload event");
}
static void refused(int status)
{
    if (++ended != 1 || status != -ENOSYS) panic("invalid gate status");
}
extern void __real_init_boot_start(void);
void __wrap_init_boot_start(void)
{
    struct b_launch c = {B46_MODE,"create","log",unexpected_cursor,unexpected_event,refused};
    if (b_configure(&c)) panic("configuration rejected");
    __real_init_boot_start();
    struct procinfo_v1 row;
    if (ended!=1 || proc_snapshot(&row,1)) panic("gate published INIT");
    uart_puts("B46 launch refused -38\n");
}
