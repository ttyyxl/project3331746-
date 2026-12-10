#include <stdint.h>
#include <kernel/block.h>
#include <kernel/mm.h>
#include <kernel/panic.h>
#include <kernel/uart.h>
#include <uapi/errno.h>

static uint8_t buffer[512];

void block_read_selftest(void)
{
    if (block_init() != 0)
        panic("timeout test initialization failed");

    uint64_t stable = page_free_count();
    for (unsigned i = 0; i < 512; ++i)
        buffer[i] = 0xa5;

    if (block_read(0, buffer) != -ETIMEDOUT)
        panic("injected timeout did not return ETIMEDOUT");
    for (unsigned i = 0; i < 512; ++i)
        if (buffer[i] != 0xa5)
            panic("timed-out read modified destination");

    /* Unknown device ownership: never reset, free, or reuse DMA pages. */
    if (page_free_count() != stable)
        panic("timeout changed retained DMA page count");

    for (unsigned attempt = 0; attempt < 3; ++attempt) {
        if (block_read(0, buffer) != -EIO ||
            block_write(0, buffer) != -EIO ||
            block_init() != -EIO || storage_fence() != -EIO)
            panic("failed device accepted further operations");
    }
    for (unsigned i = 0; i < 512; ++i)
        if (buffer[i] != 0xa5)
            panic("failed device modified caller buffer");
    if (page_free_count() != stable)
        panic("failed device changed retained pages");
    if (block_flush() != -ENOTSUP)
        panic("unsupported flush reported success");

    uint64_t status, sources;
    __asm__ volatile("csrr %0, sstatus" : "=r"(status));
    __asm__ volatile("csrr %0, sie" : "=r"(sources));
    if ((status & 2U) || sources != 0)
        panic("timeout changed interrupt policy");

    uart_puts("Block timeout and fail-closed selftest: OK\n");
}
