#include "virtio_internal.h"
#include <kernel/mm.h>
#include <stdint.h>
#include <kernel/panic.h>
#include <kernel/uart.h>

static uint32_t mmio_read(uintptr_t base, unsigned offset)
{
    __asm__ volatile("fence iorw, iorw" : : : "memory");
    uint32_t value = *(volatile uint32_t *)(base + offset);
    __asm__ volatile("fence iorw, iorw" : : : "memory");
    return value;
}

static void print_hex(uint32_t value)
{
    const char *digits = "0123456789abcdef";
    uart_puts("0x");
    for (int shift = 28; shift >= 0; shift -= 4)
        uart_putc(digits[(value >> shift) & 15]);
}


static void mmio_write(uintptr_t base, unsigned offset, uint32_t value)
{
    __asm__ volatile("fence iorw, iorw" : : : "memory");
    *(volatile uint32_t *)(base + offset) = value;
    __asm__ volatile("fence iorw, iorw" : : : "memory");
}


/* Retained for the device lifetime; never free an active DMA queue. */
static void *queue_desc;
static void *queue_avail;
static void *queue_used;

static void write_address(uintptr_t base, unsigned low_offset,
                          const void *memory)
{
    uint64_t address = (uintptr_t)memory;
    mmio_write(base, low_offset, (uint32_t)address);
    mmio_write(base, low_offset + 4, (uint32_t)(address >> 32));
}

static void setup_queue(uintptr_t base)
{
    mmio_write(base, 0x030, 0); /* QueueSel */
    if (mmio_read(base, 0x044) != 0)
        panic("queue already ready after reset");
    if (mmio_read(base, 0x034) < 8)
        panic("virtio queue too small");

    /* Separate zeroed pages satisfy descriptor/avail/used alignment. */
    queue_desc = page_alloc();
    queue_avail = page_alloc();
    queue_used = page_alloc();
    if (!queue_desc || !queue_avail || !queue_used)
        panic("virtio queue allocation failed");

    /* This probe runs with paging disabled: pointers are DMA addresses. */
    mmio_write(base, 0x038, 8); /* QueueNum */
    write_address(base, 0x080, queue_desc);
    write_address(base, 0x090, queue_avail);
    write_address(base, 0x0a0, queue_used);

    __asm__ volatile("fence iorw, iorw" : : : "memory");
    mmio_write(base, 0x044, 1); /* QueueReady */

    uint32_t status = mmio_read(base, 0x070);
    if (mmio_read(base, 0x044) != 1 ||
        !(status & 8U) || (status & (64U | 128U)))
        panic("virtio queue initialization failed");

    uart_puts("Virtio split queue ready: 8 entries OK\n");
}


static uint64_t read_time(void)
{
    uint64_t value;
    __asm__ volatile("rdtime %0" : "=r"(value) : : "memory");
    return value;
}

static void read_pattern_test(uintptr_t base)
{
    uint8_t *memory = page_alloc();
    if (!memory)
        panic("read test DMA allocation failed");

    struct block_request *request = (struct block_request *)memory;
    volatile uint8_t *data = memory + 512;
    volatile uint8_t *status = memory + 1024;
    struct virtq_desc *descriptors = queue_desc;
    volatile struct virtq_avail *available = queue_avail;
    volatile struct virtq_used *used = queue_used;
    const uint64_t sectors[] = {0, 1, 32767};
    uint16_t published = 0;
    uint16_t consumed = 0;

    /* Suppress queue completion IRQs; CPU interrupt sources remain off. */
    available->flags = 1;
    mmio_write(base, 0x070, 1 | 2 | 8 | 4); /* DRIVER_OK */
    uint32_t device_status = mmio_read(base, 0x070);
    if ((device_status & 15U) != 15U ||
        (device_status & (64U | 128U)))
        panic("virtio DRIVER_OK failed");

    for (unsigned iteration = 0; iteration < 12; ++iteration) {
        uint64_t sector = sectors[iteration % 3];
        request->type = 0; /* VIRTIO_BLK_T_IN */
        request->reserved = 0;
        request->sector = sector;
        for (unsigned i = 0; i < 512; ++i)
            data[i] = 0xa5;
        *status = 0xff;

        descriptors[0] = (struct virtq_desc){
            (uintptr_t)request, 16, 1, 1
        };
        descriptors[1] = (struct virtq_desc){
            (uintptr_t)data, 512, 1 | 2, 2
        };
        descriptors[2] = (struct virtq_desc){
            (uintptr_t)status, 1, 2, 0
        };

        available->ring[published % 8] = 0;
        __asm__ volatile("fence iorw, iorw" : : : "memory");
        ++published;
        available->index = published;
        __asm__ volatile("fence iorw, iorw" : : : "memory");
        mmio_write(base, 0x050, 0); /* Notify queue zero. */

        uint64_t start = read_time();
        while (used->index == consumed) {
            if (mmio_read(base, 0x070) & (64U | 128U))
                panic("virtio device failure during read");
            /* One second at the host-verified 10 MHz timebase. */
            if (read_time() - start > 10000000UL)
                panic("virtio read completion timeout");
        }
        __asm__ volatile("fence iorw, iorw" : : : "memory");

        if (used->index != (uint16_t)(consumed + 1) ||
            used->ring[consumed % 8].id != 0 ||
            used->ring[consumed % 8].length != 513 || *status != 0)
            panic("virtio read completion invalid");
        ++consumed;

        for (unsigned i = 0; i < 512; ++i) {
            uint8_t expected = (uint8_t)(sector + i * 17 + 3);
            if (data[i] != expected)
                panic("virtio sector content mismatch");
        }

        uint32_t pending = mmio_read(base, 0x060);
        if (pending)
            mmio_write(base, 0x064, pending);
    }

    /* All requests completed; no descriptor remains owned by the device. */
    page_free(memory);
    uart_puts("Virtio read pattern and ring wrap: 12 requests OK\n");
}

static void negotiate_features(uintptr_t base)
{
    /* Reset and verify before acknowledging this device. */
    mmio_write(base, 0x070, 0);
    unsigned attempt;
    for (attempt = 0; attempt < 100000; ++attempt) {
        if (mmio_read(base, 0x070) == 0)
            break;
    }
    if (attempt == 100000)
        panic("virtio reset timeout");

    mmio_write(base, 0x070, 1);     /* ACKNOWLEDGE */
    mmio_write(base, 0x070, 1 | 2); /* DRIVER */

    mmio_write(base, 0x014, 0);
    uint32_t low = mmio_read(base, 0x010);
    mmio_write(base, 0x014, 1);
    uint32_t high = mmio_read(base, 0x010);

    uart_puts("offered features high=");
    print_hex(high);
    uart_puts(" low=");
    print_hex(low);
    uart_puts("\n");

    /* Feature 32: modern VERSION_1 is required. */
    if (!(high & 1U))
        panic("virtio VERSION_1 feature missing");

    /* Feature 5: preserve read-only device semantics. */
    uint32_t accepted_low = low & (1U << 5);
    mmio_write(base, 0x024, 0);
    mmio_write(base, 0x020, accepted_low);
    mmio_write(base, 0x024, 1);
    mmio_write(base, 0x020, 1U);

    mmio_write(base, 0x070, 1 | 2 | 8); /* FEATURES_OK */
    uint32_t status = mmio_read(base, 0x070);
    if (!(status & 8U) || (status & (64U | 128U)))
        panic("virtio feature negotiation rejected");

    uart_puts(accepted_low ?
        "Virtio read-only feature: YES\n" :
        "Virtio read-only feature: NO\n");
    uart_puts("Virtio feature negotiation: OK\n");
    /* Queue and DRIVER_OK are intentionally not configured yet. */
}

void virtio_probe_selftest(void)
{
    unsigned blocks = 0;

    /* Fixed QEMU virt platform slots, verified from exported DTB. */
    for (unsigned slot = 1; slot <= 8; ++slot) {
        uintptr_t base = 0x10000000UL + slot * 0x1000UL;
        uint32_t magic = mmio_read(base, 0x000);
        if (magic != 0x74726976U)
            panic("virtio slot magic mismatch");

        uint32_t version = mmio_read(base, 0x004);
        uint32_t device = mmio_read(base, 0x008);

        uart_puts("virtio base=");
        print_hex((uint32_t)base);
        uart_puts(" version=");
        print_hex(version);
        uart_puts(" device=");
        print_hex(device);
        uart_puts("\n");

        /* Device ID 0 means an unoccupied transport slot. */
        if (device == 2) {
            if (version != 2)
                panic("block device requires modern MMIO v2");

            /* Modern virtio configuration generation guards split reads. */
            uint32_t low = 0, high = 0;
            int stable = 0;
            for (unsigned attempt = 0; attempt < 100; ++attempt) {
                uint32_t generation = mmio_read(base, 0x0fc);
                low = mmio_read(base, 0x100);
                high = mmio_read(base, 0x104);
                if (generation == mmio_read(base, 0x0fc)) {
                    stable = 1;
                    break;
                }
            }
            if (!stable)
                panic("capacity stable read failed");

            uart_puts("block capacity sectors: high=");
            print_hex(high);
            uart_puts(" low=");
            print_hex(low);
            uart_puts("\n");

            /* Test-fixture expectation, not a general driver restriction. */
            if (high != 0 || low != 32768)
                panic("unexpected test disk capacity");
            uart_puts("Virtio test disk capacity: 16 MiB OK\n");

            negotiate_features(base);
            setup_queue(base);
            read_pattern_test(base);
            ++blocks;
        }
    }

    if (blocks != 1)
        panic("expected exactly one virtio block device");

    uart_puts("Virtio block discovery selftest: OK\n");
}
