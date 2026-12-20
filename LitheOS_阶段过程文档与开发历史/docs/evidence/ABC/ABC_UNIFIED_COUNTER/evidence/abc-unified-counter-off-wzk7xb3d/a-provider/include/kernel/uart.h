#ifndef LITHEOS_UART_H
#define LITHEOS_UART_H

/* Early polling output; no scheduler or allocation required. */
void uart_putc(char c);
void uart_puts(const char *s);

#endif
