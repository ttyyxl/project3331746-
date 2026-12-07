#include <stdint.h>

#define UART_BASE 0x10000000UL

static void uart_putc(char c)
{
    volatile uint8_t *uart = (volatile uint8_t *)UART_BASE;
    while ((uart[5] & 0x20) == 0) {
    }
    uart[0] = (uint8_t)c;
}

static void uart_puts(const char *s)
{
    while (*s) {
        if (*s == '\n')
            uart_putc('\r');
        uart_putc(*s++);
    }
}

void kernel_main(uint64_t hart_id, uint64_t dtb_addr)
{
    (void)dtb_addr;
    uart_puts("\nLitheOS boot\n");

    if (hart_id != 0) {
        uart_puts("ERROR: expected hart 0\n");
    } else {
        uart_puts("Boot hart: 0\n");
        uart_puts("Kernel entered S-mode via OpenSBI\n");
        uart_puts("UART polling output: OK\n");
    }

    for (;;) {
        __asm__ volatile("wfi");
    }
}
