#include <kernel/arch.h>
#include <kernel/panic.h>
#include <kernel/uart.h>

_Noreturn void panic(const char *msg)
{
    (void)arch_irq_save();

    /* No sleep locks: usable before scheduler initialization. */
    uart_puts("\nPANIC: ");
    uart_puts(msg ? msg : "(no message)");
    uart_puts("\n");

    for (;;) {
        __asm__ volatile("wfi");
    }
}
