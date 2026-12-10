#include <kernel/trace.h>
#include <kernel/trace_codec.h>
#include <kernel/arch.h>
#include <kernel/panic.h>
#include <kernel/uart.h>

static char run[64], boot[64];
static char encoded[685];
static uint64_t seq, writes, fences;
static int active;

static void irqs_off(void)
{
    uint64_t status;
    __asm__ volatile("csrr %0, sstatus" : "=r"(status));
    if (status & ARCH_SSTATUS_SIE)
        panic("trace requires SIE off");
}

static void identifier(char *dst, const char *src)
{
    if (!src)
        panic("trace missing identifier");
    unsigned i;
    for (i = 0; src[i]; ++i) {
        unsigned char c = (unsigned char)src[i];
        if (i >= 63 || !((c >= 'a' && c <= 'z') ||
            (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '_' || c == '-' || c == '.'))
            panic("invalid trace identifier");
        dst[i] = (char)c;
    }
    if (i == 0)
        panic("empty trace identifier");
    dst[i] = 0;
}

static void number(uint64_t value)
{
    char digits[20];
    unsigned count = 0;
    do {
        digits[count++] = (char)('0' + value % 10);
        value /= 10;
    } while (value);
    while (count)
        uart_putc(digits[--count]);
}

static void increment(uint64_t *value)
{
    if (*value == UINT64_MAX)
        panic("trace counter overflow");
    ++*value;
}

static void prefix(const char *event)
{
    irqs_off();
    if (!active)
        panic("trace outside active session");
    increment(&seq);
    uart_puts("@@LITHE1 {\"schema\":1,\"run_id\":\"");
    uart_puts(run);
    uart_puts("\",\"boot_id\":\"");
    uart_puts(boot);
    uart_puts("\",\"seq\":");
    number(seq);
    uart_puts(",\"event\":\"");
    uart_puts(event);
    uart_putc('"');
}

void trace_begin(const char *run_id, const char *boot_id,
                 const char *git_commit, uint32_t disk_version)
{
    irqs_off();
    if (active || seq)
        panic("trace session already used");
    char commit[64];
    identifier(run, run_id);
    identifier(boot, boot_id);
    identifier(commit, git_commit);
    active = 1;
    prefix("BOOT");
    uart_puts(",\"git_commit\":\"");
    uart_puts(commit);
    uart_puts("\",\"disk_version\":");
    number(disk_version);
    uart_puts(",\"profile\":\"model-ordered-512\",\"trace_version\":1}\n");
}

void trace_write_ok(uint64_t block, const uint8_t *snapshot)
{
    irqs_off();
    if (!snapshot)
        panic("trace missing snapshot");
    trace_encode_sector(snapshot, encoded);
    uint32_t crc = trace_sector_crc32(snapshot);
    increment(&writes);
    prefix("WRITE_OK");
    uart_puts(",\"write_index\":");
    number(writes);
    uart_puts(",\"block\":");
    number(block);
    uart_puts(",\"length\":512,\"data_b64\":\"");
    uart_puts(encoded);
    uart_puts("\",\"data_crc32\":\"");
    static const char hex[] = "0123456789abcdef";
    for (int shift = 28; shift >= 0; shift -= 4)
        uart_putc(hex[(crc >> shift) & 15]);
    uart_puts("\",\"phase\":\"NONE\",\"txn_id\":0}\n");
}

void trace_write_error(uint64_t block, int error)
{
    prefix("WRITE_ERROR");
    uart_puts(",\"block\":");
    number(block);
    uart_puts(",\"errno\":");
    /* Driver passes negative errno; emit its positive magnitude. */
    if (error >= 0)
        panic("trace invalid write error");
    number((uint64_t)(-(int64_t)error));
    uart_puts(",\"phase\":\"NONE\",\"txn_id\":0}\n");
}

void trace_model_fence(void)
{
    increment(&fences);
    prefix("MODEL_FENCE");
    uart_puts(",\"fence_index\":");
    number(fences);
    uart_puts(",\"after_write_index\":");
    number(writes);
    uart_puts("}\n");
}

void trace_end(void)
{
    prefix("TRACE_END");
    uart_puts(",\"success_write_count\":");
    number(writes);
    uart_puts(",\"event_count\":");
    number(seq); /* Includes this TRACE_END event. */
    uart_puts("}\n");
    active = 0;
}
