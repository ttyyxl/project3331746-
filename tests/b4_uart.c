/* Private test ecall, linked only by b4_uart.mk. No console FD emulation. */
#include <kernel/proc.h>
#include <kernel/uart.h>
#include <kernel/uart_rx.h>
#include <kernel/panic.h>

extern void __real_syscall_dispatch(struct trapframe *);
extern int uart_rx_verify_blocked(void);

void __wrap_syscall_dispatch(struct trapframe *tf)
{
    static unsigned lines;
    if (tf->a7 != 0x7000) {
        __real_syscall_dispatch(tf);
        return;
    }
    if (lines == 6) {
        if (!uart_rx_verify_blocked() || uart_rx_dropped())
            panic("UART sleep, resume or overflow");
        uart_puts("B4 UART six reads resumed, zero drops\n");
        tf->a0 = (uint64_t)-1;
        return;
    }
    static int started;
    if (!started++) uart_puts("B4 UART next\n");
    unsigned char byte;
    if (uart_read(&byte, 1) != 1)
        panic("UART receive");
    if (byte == '\r' && ++lines < 6)
        uart_puts("B4 UART next\n");
    tf->a0 = byte;
}
