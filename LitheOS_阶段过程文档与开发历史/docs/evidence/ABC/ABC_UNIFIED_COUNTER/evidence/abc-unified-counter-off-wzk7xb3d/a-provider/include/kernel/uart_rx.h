#ifndef LITHEOS_UART_RX_H
#define LITHEOS_UART_RX_H
#include <stddef.h>
#include <stdint.h>
/* Fixed QEMU virt, hart 0 S-context. Init once, after paging and proc_init,
 * with SIE off. UART_INPUT=1 links these interfaces. */
void uart_rx_init(void);
void uart_external_irq(void);
/* Kernel buffer only. Raw bytes, no echo/editing/CR conversion/EOF semantics.
 * Return 1..n available bytes (short reads allowed), 0 for n=0; -EINVAL for
 * invalid buffer/count, -EAGAIN before init, -EPERM without a current process.
 * Empty reads sleep; caller holds no locks. May enter with SIE on or off;
 * restores entry SIE. C must release file/inode locks before calling. */
int uart_read(void *dst, size_t n);
/* Saturating count of bytes dropped when the 256-byte software ring is full.
 * Existing buffered bytes are retained. Hardware overruns are not counted. */
uint64_t uart_rx_dropped(void);
#endif
