#include <kernel/boot_config.h>
#include <kernel/uart.h>
#include <kernel/panic.h>
static void field(const char *k,const char *v)
{
    uart_puts(k); uart_puts(v); uart_putc('\n');
}
void kernel_main(unsigned long hart,unsigned long dtb)
{
    (void)dtb;
    if (hart) panic("config probe hart");
    struct boot_config c;
    int r=boot_config_read(&c);
    if (r) {
        uart_puts("BOOT_CONFIG: REJECT\n");
    } else {
        field("mode=",c.mode); field("scenario=",c.scenario);
        field("journal=",c.journal); field("run_id=",c.run_id);
        field("boot_id=",c.boot_id);
        uart_puts("BOOT_CONFIG: ACCEPT\n");
    }
    for (;;) __asm__ volatile("wfi");
}
