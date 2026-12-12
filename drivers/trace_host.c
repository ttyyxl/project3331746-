#include <stdint.h>
#include <kernel/trace.h>
#include <kernel/arch.h>
#include <kernel/panic.h>

/* Fixed QEMU virt address, verified from this platform's DTB.
 * Bare mode or an explicitly mapped supervisor-RW page; no concurrent access.
 */
#define BASE 0x10100000UL
static void select_item(uint16_t item)
{
    /* MMIO selector is big-endian; data is a byte stream. */
    uint16_t be = (uint16_t)((item << 8) | (item >> 8));
    __asm__ volatile("fence iorw, iorw" : : : "memory");
    *(volatile uint16_t *)(BASE + 8) = be;
    __asm__ volatile("fence iorw, iorw" : : : "memory");
}

static uint8_t read_byte(void)
{
    uint8_t value = *(volatile uint8_t *)BASE;
    __asm__ volatile("fence iorw, iorw" : : : "memory");
    return value;
}

static uint32_t read_be32(void)
{
    uint32_t value = 0;
    for (unsigned i = 0; i < 4; ++i)
        value = (value << 8) | read_byte();
    return value;
}


static int name_matches(const char *actual, const char *expected)
{
    for (unsigned i = 0; i < 56; ++i) {
        if (actual[i] != expected[i])
            return 0;
        if (expected[i] == 0)
            return 1;
    }
    return 0;
}

static int allowed(unsigned char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
}

static void read_identifier(const char *wanted, char *out)
{
    select_item(0x19);
    uint32_t count = read_be32();
    if (count > 256)
        panic("trace fw_cfg directory invalid");
    uint16_t selected = 0;
    uint32_t length = 0;
    unsigned found = 0;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t size = read_be32();
        uint16_t item = (uint16_t)read_byte() << 8;
        item |= read_byte();
        (void)read_byte();
        (void)read_byte();
        char name[56];
        for (unsigned j = 0; j < 56; ++j)
            name[j] = (char)read_byte();
        if (name_matches(name, wanted)) {
            ++found;
            selected = item;
            length = size;
        }
    }
    if (found == 0)
        panic("trace host identifier missing");
    if (found != 1 || length == 0 || length > 63)
        panic("trace host identifier size invalid");
    select_item(selected);
    for (unsigned i = 0; i < length; ++i) {
        unsigned char c = read_byte();
        if (!allowed(c))
            panic("trace host identifier character invalid");
        out[i] = (char)c;
    }
    out[length] = 0;
}

void trace_begin_host(const char *git_commit, uint32_t disk_version)
{
    uint64_t status, sources;
    __asm__ volatile("csrr %0, sstatus" : "=r"(status));
    __asm__ volatile("csrr %0, sie" : "=r"(sources));
    if ((status & ARCH_SSTATUS_SIE) || sources != 0)
        panic("trace host config requires IRQs off");
    select_item(0);
    static const char signature[] = "QEMU";
    for (unsigned i = 0; i < 4; ++i)
        if (read_byte() != (uint8_t)signature[i])
            panic("trace fw_cfg signature mismatch");
    char run_id[64], boot_id[64];
    read_identifier("opt/litheos/run_id", run_id);
    read_identifier("opt/litheos/boot_id", boot_id);
    /* Both identifiers validated before any BOOT event or disk operation. */
    trace_begin(run_id, boot_id, git_commit, disk_version);
}
