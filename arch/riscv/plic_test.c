#include <kernel/plic.h>
#include <kernel/panic.h>
#include <kernel/uart.h>

void plic_selftest(void)
{
    /* No device requests have been submitted in this test mode. */
    plic_block_init(8);
    if (plic_claim() != 0)
        panic("unexpected pending PLIC interrupt");
    plic_block_disable();
    uart_puts("PLIC supervisor configuration and idle claim: OK\n");
}
