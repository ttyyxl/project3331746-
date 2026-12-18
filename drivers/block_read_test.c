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
        panic("block_init failed");

    struct block_caps caps;
    block_get_caps(&caps);
    if (caps.sector_bytes != 512 || caps.sector_count != 32768 ||
        caps.atomic_model_bytes != 512 || caps.flush_supported)
        panic("block capabilities mismatch");

    uint64_t stable = page_free_count();
    if (block_init() != 0 || page_free_count() != stable)
        panic("repeated block_init changed resources");

    for (unsigned i = 0; i < 512; ++i)
        buffer[i] = 0xa5;
    if (block_read(32768, buffer) != -EINVAL ||
        block_read(0, 0) != -EINVAL)
        panic("invalid block read not rejected");
    for (unsigned i = 0; i < 512; ++i)
        if (buffer[i] != 0xa5)
            panic("invalid read modified destination");

    if (block_write(0, buffer) != -EPERM)
        panic("read-only write not rejected");
    if (block_write(32768, buffer) != -EINVAL ||
        block_write(0, 0) != -EINVAL)
        panic("invalid write arguments not rejected");
    uart_puts("Public block read-only write rejection: OK\n");

    const blkno_t sectors[] = {0, 1, 32767};
    for (unsigned iteration = 0; iteration < 12; ++iteration) {
        blkno_t sector = sectors[iteration % 3];
        if (block_read(sector, buffer) != 0)
            panic("public block_read failed");
        for (unsigned i = 0; i < 512; ++i)
            if (buffer[i] != (uint8_t)(sector + i * 17 + 3))
                panic("public block_read content mismatch");
    }
    if (page_free_count() != stable)
        panic("block reads leaked pages");

    if (block_flush() != -ENOTSUP)
        panic("unsupported flush reported success");
    if (storage_fence() != 0)
        panic("model storage fence failed");
    uart_puts("Block flush rejection and model fence: OK\n");
    uart_puts("Public block initialization and caps: OK\n");
    uart_puts("Public block invalid arguments: OK\n");
    uart_puts("Public block read and ring wrap: 12 requests OK\n");
}
