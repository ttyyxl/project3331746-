/* Test-only provider faults and exact comparison across the real syscall. */
#include <kernel/fs.h>
#include <kernel/block.h>
#include <kernel/buf.h>
#include <kernel/uart.h>
#include <kernel/panic.h>
static unsigned calls;
void __real_fs_stats(struct fsstat_v1 *);
static void number(uint64_t n)
{
    char text[24];
    unsigned k = 0;
    do { text[k++] = '0' + n % 10; n /= 10; } while (n);
    while (k) uart_putc(text[--k]);
}
void __wrap_fs_stats(struct fsstat_v1 *out)
{
    ++calls;
    if (calls == 3) buf_read_fail_block = 52;
    __real_fs_stats(out);
    if (calls == 3) {
        buf_read_fail_block = 0;
        const unsigned char *p = (const unsigned char *)out;
        for (unsigned i=0; i<sizeof(*out); ++i)
            if (p[i]) panic("B410 failed snapshot not zero");
        uart_puts("B410_REAL_STATS_FAILURE_ZERO\n");
    } else {
        if (out->version != UAPI_VERSION || out->size != sizeof(*out) ||
            out->raw_block_writes != block_successful_write_count())
            panic("B410 device snapshot mismatch");
    }
    if (calls == 4) ++out->version;
    if (calls == 5) --out->size;
    if (calls == 6) out->raw_block_writes = (1ULL << 40) + 3;
    uart_puts("B410_STATS call=");
    number(calls);
    uart_puts(" raw=");
    number(out->raw_block_writes);
    uart_puts(" device=");
    number(block_successful_write_count());
    uart_putc('\n');
}
