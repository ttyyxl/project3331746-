/* Standalone diagnostics. No storage provider, no V1 trace claims. */
#include "../kernel/workload.h"
#include <kernel/uart.h>
#include <kernel/panic.h>

static void number(uint64_t n)
{
    if (n>=10) number(n/10);
    uart_putc('0'+n%10);
}

static uint64_t cursor(void) { return 0; }

static void observe(const struct b_event *e)
{
    uart_puts("B4 ");
    uart_puts(e->event);
    uart_puts(" ");
    number(e->op_id);
    uart_puts(" ");
    uart_puts(e->op);
    uart_puts(" ");
    uart_puts(e->path);
    uart_puts(" result=");
    if (e->return_value<0) uart_putc('-');
    number(e->return_value<0 ? 0-(uint64_t)e->return_value : (uint64_t)e->return_value);
    uart_puts(" after_write_index=");
    number(e->after_write_index);
    uart_putc('\n');
}

static void finish(int status)
{
    uart_puts("B4 workload exit=");
    number((unsigned)status);
    uart_putc('\n');
}

void b_probe_configure(void)
{
    struct b_launch c = {"workload", B_SCENARIO, "log", cursor, observe, finish};
    if (b_configure(&c)) panic("bad workload configuration");
}
