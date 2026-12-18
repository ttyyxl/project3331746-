#ifdef CONFIG_BLOCK_TRACE
#include <kernel/trace.h>
#endif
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
#ifdef CONFIG_BLOCK_TRACE
    trace_begin_host(TRACE_GIT_COMMIT, 0);
#endif

    if (block_init() != 0)
        panic("write test initialization failed");

    struct block_caps caps;
    block_get_caps(&caps);
    if (caps.sector_count != 32768 || caps.sector_bytes != 512)
        panic("write test disk mismatch");

#ifdef TEST_TRACE_WRITE_TIMEOUT
    for (unsigned i = 0; i < 512; ++i)
        source[i] = 0x5a;
    uint64_t retained = page_free_count();
    if (block_write(2, source) != -ETIMEDOUT)
        panic("trace write timeout not observed");
    if (block_write(2, source) != -EIO || storage_fence() != -EIO ||
        block_init() != -EIO || page_free_count() != retained)
        panic("trace write timeout did not fail closed");
    trace_end();
    uart_puts("Write timeout trace and fail-closed: OK\n");
    return;
#endif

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
#ifdef TEST_WRITE_CONTEXT
        if (block_write_ctx(sector, source,
                            (enum trace_write_phase)(iteration % 9),
                            iteration % 9 ? 42 : 0) != 0)
#else
        if (block_write(sector, source) != 0)
#endif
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
#ifdef CONFIG_BLOCK_TRACE
    trace_end();
#endif

}
