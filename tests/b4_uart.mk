# Overlay for an isolated test build with A's unmodified UART candidate.
CFLAGS += -DCONFIG_UART_RX -DUART_RX_VERIFY -Wl,--wrap=syscall_dispatch
INIT_USER_FLAGS_EXTRA += -DB_UART_TEST
SOURCES += kernel/uart_rx.c tests/b4_uart.c
$(KERNEL): kernel/uart_rx.c tests/b4_uart.c
