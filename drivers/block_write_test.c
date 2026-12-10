#include <stdint.h>
#include <kernel/block.h>
#include <kernel/mm.h>
#include <kernel/panic.h>
#include <kernel/uart.h>
#include <uapi/errno.h>

static uint8_t source[512];
static uint8_t result[512];

void block_write_selftest(void)
{
    if (block_init() != 0)
        panic("write test initialization failed");

    struct block_caps caps;
    block_get_caps(&caps);
    if (caps.sector_count != 32768 || caps.sector_bytes != 512)
        panic("write test disk mismatch");

    uint64_t before = page_free_count();
    if (block_write(32768, source) != -EINVAL ||
        block_write(0, 0) != -EINVAL)
        panic("invalid write arguments accepted");

    const blkno_t sectors[] = {2, 17, 32766};
    for (unsigned iteration = 0; iteration < 12; ++iteration) {
        blkno_t sector = sectors[iteration % 3];
        for (unsigned i = 0; i < 512; ++i) {
            source[i] = (uint8_t)(iteration * 29 + i * 7 + 11);
            result[i] = 0xa5;
        }
        if (block_write(sector, source) != 0)
            panic("public block_write failed");
        if (block_read(sector, result) != 0)
            panic("write test readback failed");
        for (unsigned i = 0; i < 512; ++i) {
            uint8_t expected = (uint8_t)(iteration * 29 + i * 7 + 11);
            if (result[i] != expected || source[i] != expected)
                panic("write readback or source mismatch");
        }
    }
    if (page_free_count() != before)
        panic("write test leaked pages");

    if (block_flush() != -ENOTSUP)
        panic("unsupported flush reported success");
    if (storage_fence() != 0)
        panic("model storage fence failed");
    uart_puts("Block flush rejection and model fence: OK\n");
    uart_puts("Public block write/readback: 12 writes OK\n");
}
