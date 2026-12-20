#ifdef CONFIG_BLOCK_TRACE
#include <kernel/trace.h>
#endif
#ifdef TEST_BLOCK_IRQ
#include <kernel/plic.h>
#endif
#include <kernel/uart.h>
#include <stddef.h>
#include <stdint.h>
#include <kernel/arch.h>
#include <kernel/block.h>
#include <kernel/trace.h>
#include <kernel/mm.h>
#include <kernel/panic.h>
#include <uapi/errno.h>
#include "virtio_internal.h"

static struct {
    uintptr_t base;
    struct block_caps caps;
    void *desc;
    void *avail;
    void *used;
    void *request;
    uint16_t published;
    uint16_t consumed;
    int ready;
    int attempted;
    int readonly;
} disk;

/* Runtime callbacks are installed once, before starting process consumers.
 * They are invoked with local IRQs disabled; no device spinlock is held.
 * The sleeping lock remains owned until completion AND trace emission. */
static struct block_runtime_ops runtime_ops;
static int runtime_enabled;
static int request_owned;
static uint64_t successful_writes;
uint64_t block_successful_write_count(void)
{
    uint64_t irq = arch_irq_save();
    uint64_t value = successful_writes;
    arch_irq_restore(irq);
    return value;
}

int block_runtime_enable(const struct block_runtime_ops *ops)
{
    uint64_t irq = arch_irq_save();
    uint64_t sources;
    __asm__ volatile("csrr %0, sie" : "=r"(sources));
    int rc = 0;
    if (irq || sources || runtime_enabled || request_owned)
        rc = -EBUSY;
    else if (!disk.ready)
        rc = -EIO;
    else if (!ops || !ops->allowed || !ops->lock || !ops->unlock)
        rc = -EINVAL;
#ifdef TEST_BLOCK_IRQ
    else
        rc = -ENOTSUP;
#else
    else {
        runtime_ops = *ops;
        runtime_enabled = 1;
    }
#endif
    arch_irq_restore(irq);
    return rc;
}

static int request_enter(uint64_t *entry_irq)
{
    *entry_irq = arch_irq_save();
    if (runtime_enabled) {
        if (!runtime_ops.allowed()) {
            arch_irq_restore(*entry_irq);
            return -EPERM;
        }
        int rc = runtime_ops.lock();
        if (rc != 0) {
            arch_irq_restore(*entry_irq);
            return rc < 0 ? rc : -EIO;
        }
    }
    if (request_owned) {
        if (runtime_enabled)
            runtime_ops.unlock();
        arch_irq_restore(*entry_irq);
        return -EBUSY;
    }
    request_owned = 1;
    arch_irq_restore(*entry_irq);
    return 0;
}

static void request_leave(uint64_t entry_irq)
{
    (void)arch_irq_save();
    request_owned = 0;
    if (runtime_enabled)
        runtime_ops.unlock();
    arch_irq_restore(entry_irq);
}

static uint32_t reg_read(unsigned offset)
{
    __asm__ volatile("fence iorw, iorw" : : : "memory");
    uint32_t value = *(volatile uint32_t *)(disk.base + offset);
    __asm__ volatile("fence iorw, iorw" : : : "memory");
    return value;
}

static void reg_write(unsigned offset, uint32_t value)
{
    __asm__ volatile("fence iorw, iorw" : : : "memory");
    *(volatile uint32_t *)(disk.base + offset) = value;
    __asm__ volatile("fence iorw, iorw" : : : "memory");
}

/* Only driver-owned, page-allocated buffers reach this helper. */
static uint64_t dma_address(const void *memory, uint64_t length)
{
#ifdef TEST_BLOCK_PAGING
    uint64_t physical;
    if (kernel_dma_address(memory, length, &physical) != 0)
        panic("invalid block DMA mapping");
    return physical;
#else
    (void)length;
    return (uintptr_t)memory;
#endif
}

#ifdef TEST_BLOCK_IRQ
static volatile uint64_t irq_events;
static volatile int irq_waiting;
static unsigned block_irq;

_Noreturn void arch_kernel_fault(uint64_t, uint64_t, uint64_t, uint64_t);

void arch_kernel_irq_dispatch(uint64_t cause, uint64_t epc,
                              uint64_t tval, uint64_t status)
{
    if (cause != ((1UL << 63) | 9UL) || !(status & (1UL << 8)))
        arch_kernel_fault(cause, epc, tval, status);

    uint32_t id = plic_claim();
    if (id == 0)
        return;
    if (id != block_irq) {
        plic_complete(id);
        panic("unexpected PLIC IRQ");
    }

    uint32_t pending = reg_read(0x060);
    if (pending)
        reg_write(0x064, pending);
    plic_complete(id);
    if (!irq_waiting || !(pending & 1U) || (pending & ~1U))
        panic("unexpected virtio interrupt status");
    ++irq_events;
}
#endif

static void set_address(unsigned offset, void *memory)
{
    uint64_t pa = dma_address(memory, PAGE_SIZE);
    reg_write(offset, (uint32_t)pa);
    reg_write(offset + 4, (uint32_t)(pa >> 32));
}

/* Only used before QueueReady: device cannot own these pages yet. */
static int early_failure(int error)
{
    if (disk.desc)
        page_free(disk.desc);
    if (disk.avail)
        page_free(disk.avail);
    if (disk.used)
        page_free(disk.used);
    if (disk.request)
        page_free(disk.request);
    disk.desc = disk.avail = disk.used = disk.request = NULL;
    return error;
}

static int unsupported_address_mode(uint64_t satp)
{
#ifdef TEST_BLOCK_PAGING
    return (satp >> 60) != 8;
#else
    return satp != 0;
#endif
}

int block_init(void)
{
    if (disk.ready)
        return 0;
    if (disk.attempted)
        return -EIO;

    uint64_t status, satp, sources;
    __asm__ volatile("csrr %0, sstatus" : "=r"(status));
    __asm__ volatile("csrr %0, satp" : "=r"(satp));
    __asm__ volatile("csrr %0, sie" : "=r"(sources));
    if ((status & ARCH_SSTATUS_SIE) || unsupported_address_mode(satp) || sources != 0)
        return -ENOTSUP;

    disk.attempted = 1;

    /* Fixed QEMU platform slots, not general DTB discovery. */
    unsigned found = 0;
    for (unsigned slot = 1; slot <= 8; ++slot) {
        uintptr_t base = 0x10000000UL + slot * 0x1000UL;
        volatile uint32_t *registers = (volatile uint32_t *)base;
        __asm__ volatile("fence iorw, iorw" : : : "memory");
        if (registers[0] == 0x74726976U && registers[2] == 2) {
            disk.base = base;
            ++found;
        }
    }
    if (found == 0)
        return -EIO;
    if (found != 1 || reg_read(0x004) != 2)
        return -ENOTSUP;

    reg_write(0x070, 0);
    unsigned attempt;
    for (attempt = 0; attempt < 100000; ++attempt)
        if (reg_read(0x070) == 0)
            break;
    if (attempt == 100000)
        return -ETIMEDOUT;

    reg_write(0x070, 1);
    reg_write(0x070, 1 | 2);

    reg_write(0x014, 0);
    uint32_t low = reg_read(0x010);
    reg_write(0x014, 1);
    if (!(reg_read(0x010) & 1U))
        return -ENOTSUP;

    disk.readonly = (low & (1U << 5)) != 0;
    reg_write(0x024, 0);
    reg_write(0x020, low & (1U << 5));
    reg_write(0x024, 1);
    reg_write(0x020, 1);
    reg_write(0x070, 1 | 2 | 8);
    status = reg_read(0x070);
    if (!(status & 8U) || (status & (64U | 128U)))
        return -EIO;

    int stable = 0;
    for (attempt = 0; attempt < 100; ++attempt) {
        uint32_t generation = reg_read(0x0fc);
        uint32_t lo = reg_read(0x100);
        uint32_t hi = reg_read(0x104);
        if (generation == reg_read(0x0fc)) {
            disk.caps.sector_count = ((uint64_t)hi << 32) | lo;
            stable = 1;
            break;
        }
    }
    if (!stable)
        return -EIO;
    if (disk.caps.sector_count < 32768)
        return -EINVAL;

    disk.caps.sector_bytes = 512;
    disk.caps.atomic_model_bytes = 512;
    disk.caps.flush_supported = false;

    reg_write(0x030, 0);
    if (reg_read(0x044) != 0 || reg_read(0x034) < 8)
        return -EIO;

    disk.desc = page_alloc();
    disk.avail = page_alloc();
    disk.used = page_alloc();
    disk.request = page_alloc();
    if (!disk.desc || !disk.avail || !disk.used || !disk.request)
        return early_failure(-ENOMEM);

#ifdef TEST_BLOCK_IRQ
    ((struct virtq_avail *)disk.avail)->flags = 0;
#else
    ((struct virtq_avail *)disk.avail)->flags = 1;
#endif
    reg_write(0x038, 8);
    set_address(0x080, disk.desc);
    set_address(0x090, disk.avail);
    set_address(0x0a0, disk.used);
    reg_write(0x044, 1);

    /*
     * After QueueReady retain DMA memory even on failure.
     * No reset/recovery reuse is attempted in this milestone.
     */
    if (reg_read(0x044) != 1)
        return -EIO;

    reg_write(0x070, 1 | 2 | 8 | 4);
    status = reg_read(0x070);
    if ((status & 15U) != 15U || (status & (64U | 128U)))
        return -EIO;

#ifdef TEST_BLOCK_IRQ
    block_irq = (unsigned)((disk.base - 0x10000000UL) / 0x1000UL);
    plic_block_init(block_irq);
#endif
    disk.ready = 1;
    uart_puts("Storage profile: model-ordered-512\n");
    return 0;
}

void block_get_caps(struct block_caps *out)
{
    if (!disk.ready || out == NULL)
        panic("block_get_caps requires initialized device and output");
    *out = disk.caps;
}

static uint64_t block_time(void)
{
    uint64_t value;
    __asm__ volatile("rdtime %0" : "=r"(value) : : "memory");
    return value;
}

static int block_transfer_owned(blkno_t bno, void *dst512,
                          const void *src512, int writing,
                          enum trace_write_phase phase, uint64_t txn_id)
{
#ifndef CONFIG_BLOCK_TRACE
    (void)phase;
    (void)txn_id;
#endif
    uint64_t irq = arch_irq_save();
    uint64_t satp, sources;
    __asm__ volatile("csrr %0, satp" : "=r"(satp));
    __asm__ volatile("csrr %0, sie" : "=r"(sources));

    if (unsupported_address_mode(satp) ||
        (!runtime_enabled && (sources != 0 || (irq & ARCH_SSTATUS_SIE)))) {
        arch_irq_restore(irq);
        return -ENOTSUP;
    }
    if (!disk.ready) {
        arch_irq_restore(irq);
        return -EIO;
    }
    if ((writing ? src512 == NULL : dst512 == NULL) ||
        (uint64_t)bno >= disk.caps.sector_count) {
        arch_irq_restore(irq);
        return -EINVAL;
    }

    if (writing && disk.readonly) {
        arch_irq_restore(irq);
        return -EPERM;
    }

    if (runtime_enabled)
        arch_irq_restore(irq);

    if (writing && successful_writes == UINT64_MAX) {
        arch_irq_restore(irq);
        return -EOVERFLOW;
    }
    uint8_t *memory = disk.request;
    uint64_t request_pa = dma_address(memory, PAGE_SIZE);
    struct block_request *request = (struct block_request *)memory;
    volatile uint8_t *data = memory + 512;
    volatile uint8_t *completion = memory + 1024;
    struct virtq_desc *descriptors = disk.desc;
    volatile struct virtq_avail *available = disk.avail;
    volatile struct virtq_used *used = disk.used;

    request->type = writing ? 1U : 0U;
    request->reserved = 0;
    request->sector = bno;
    *completion = 0xff;
    if (writing) {
        const uint8_t *source = src512;
        for (unsigned i = 0; i < 512; ++i)
            data[i] = source[i];
    }


    descriptors[0] = (struct virtq_desc){
        request_pa, 16, 1, 1
    };
    descriptors[1] = (struct virtq_desc){
        request_pa + 512, 512, writing ? 1 : (1 | 2), 2
    };
    descriptors[2] = (struct virtq_desc){
        request_pa + 1024, 1, 2, 0
    };

#ifdef TEST_BLOCK_IRQ
    uint64_t previous_events = irq_events;
    irq_waiting = 1;
#endif
    available->ring[disk.published % 8] = 0;
    __asm__ volatile("fence iorw, iorw" : : : "memory");
    ++disk.published;
    available->index = disk.published;
    __asm__ volatile("fence iorw, iorw" : : : "memory");
    reg_write(0x050, 0);

#ifdef TEST_BLOCK_IRQ
    __asm__ volatile("csrs sie, %0" : : "r"(1UL << 9) : "memory");
    arch_irq_restore(ARCH_SSTATUS_SIE);
#endif
#ifdef BLOCK_RUNTIME_TEST
    block_runtime_poll_hook();
#endif
    uint64_t start = block_time();
    while (
#ifdef TEST_BLOCK_TIMEOUT
        /* Test only: suppress completion observation, not device DMA. */
        1
#else
#ifdef TEST_BLOCK_IRQ
        irq_events == previous_events || used->index == disk.consumed
#else
        used->index == disk.consumed
#endif
#endif
    ) {
        if (reg_read(0x070) & (64U | 128U)) {
#ifdef TEST_BLOCK_IRQ
            (void)arch_irq_save();
            __asm__ volatile("csrc sie, %0" : : "r"(1UL << 9) : "memory");
            plic_block_disable();
            irq_waiting = 0;
#endif
            disk.ready = 0;
            arch_irq_restore(irq);
#ifdef CONFIG_BLOCK_TRACE
            if (writing)
                trace_write_error_ctx((uint64_t)bno, -EIO, phase, txn_id);
#endif
            return -EIO;
        }
        /* Temporary fixed-platform timeout: verified 10 MHz timebase. */
        if (block_time() - start > 10000000UL) {
#ifdef TEST_BLOCK_IRQ
            (void)arch_irq_save();
            __asm__ volatile("csrc sie, %0" : : "r"(1UL << 9) : "memory");
            plic_block_disable();
            irq_waiting = 0;
#endif
            disk.ready = 0;
            arch_irq_restore(irq);
#ifdef CONFIG_BLOCK_TRACE
            if (writing)
                trace_write_error_ctx((uint64_t)bno, -ETIMEDOUT, phase, txn_id);
#endif
            return -ETIMEDOUT;
        }
    }
    __asm__ volatile("fence iorw, iorw" : : : "memory");

#ifdef TEST_BLOCK_IRQ
    (void)arch_irq_save();
    __asm__ volatile("csrc sie, %0" : : "r"(1UL << 9) : "memory");
    irq_waiting = 0;
    if (irq_events != previous_events + 1)
        panic("virtio completion IRQ count mismatch");
#endif

    unsigned slot = disk.consumed % 8;
    uint32_t completed_id = used->ring[slot].id;
#ifdef TEST_BLOCK_BAD_ID
    /* Test only: corrupt the observed ID after device completion. */
    completed_id = 1;
#endif
    if (used->index != (uint16_t)(disk.consumed + 1) ||
        completed_id != 0) {
        disk.ready = 0;
#ifdef CONFIG_BLOCK_TRACE
        if (writing)
            trace_write_error_ctx((uint64_t)bno, -EIO, phase, txn_id);
#endif
        arch_irq_restore(irq);
        return -EIO;
    }
    ++disk.consumed;

    uint32_t pending = reg_read(0x060);
    if (pending)
        reg_write(0x064, pending);

    uint8_t result = *completion;
    if (result != 0) {
        if (result != 1 && result != 2)
            disk.ready = 0;
        arch_irq_restore(irq);
#ifdef CONFIG_BLOCK_TRACE
        if (writing)
            trace_write_error_ctx((uint64_t)bno, result == 2 ? -ENOTSUP : -EIO, phase, txn_id);
#endif
        return result == 2 ? -ENOTSUP : -EIO;
    }
    if (used->ring[slot].length != (writing ? 1U : 513U)) {
        disk.ready = 0;
#ifdef CONFIG_BLOCK_TRACE
        if (writing)
            trace_write_error_ctx((uint64_t)bno, -EIO, phase, txn_id);
#endif
        arch_irq_restore(irq);
        return -EIO;
    }

    if (writing) {
        uint64_t count_irq = arch_irq_save();
        ++successful_writes;
        arch_irq_restore(count_irq);
    }

#ifdef CONFIG_BLOCK_TRACE
    if (writing)
        trace_write_ok_ctx((uint64_t)bno, memory + 512, phase, txn_id);
#endif

    if (!writing) {
        uint8_t *destination = dst512;
        for (unsigned i = 0; i < 512; ++i)
            destination[i] = data[i];
    }

#ifdef TEST_BLOCK_IRQ
    uart_puts("Virtio completion IRQ verified: OK\n");
#endif
    arch_irq_restore(irq);
    return 0;
}

static int block_transfer(blkno_t bno, void *dst512,
                          const void *src512, int writing,
                          enum trace_write_phase phase, uint64_t txn_id)
{
    uint64_t irq;
    int rc = request_enter(&irq);
    if (rc != 0)
        return rc;
    rc = block_transfer_owned(bno, dst512, src512, writing, phase, txn_id);
    request_leave(irq);
    return rc;
}

int block_read(blkno_t bno, void *dst512)
{
    return block_transfer(bno, dst512, NULL, 0, TRACE_PHASE_NONE, 0);
}

int block_write(blkno_t bno, const void *src512)
{
    return block_transfer(bno, NULL, src512, 1, TRACE_PHASE_NONE, 0);
}

int block_write_ctx(blkno_t bno, const void *src512,
                    enum trace_write_phase phase, uint64_t txn_id)
{
    /* Reject invalid context before submitting any request or trace output. */
    if ((unsigned)phase > (unsigned)TRACE_PHASE_RECOVERY_CLEAR)
        return -EINVAL;
    return block_transfer(bno, NULL, src512, 1, phase, txn_id);
}

int block_flush(void)
{
    /* FLUSH was neither negotiated nor implemented. */
    return -ENOTSUP;
}

static int storage_fence_owned(void)
{
    uint64_t irq = arch_irq_save();
    uint64_t satp, sources;
    __asm__ volatile("csrr %0, satp" : "=r"(satp));
    __asm__ volatile("csrr %0, sie" : "=r"(sources));

    if (unsupported_address_mode(satp) ||
        (!runtime_enabled && (sources != 0 || (irq & ARCH_SSTATUS_SIE)))) {
        arch_irq_restore(irq);
        return -ENOTSUP;
    }
    if (!disk.ready || disk.published != disk.consumed) {
        arch_irq_restore(irq);
        return -EIO;
    }

    __asm__ volatile("fence iorw, iorw" : : : "memory");
    arch_irq_restore(irq);
#ifdef CONFIG_BLOCK_TRACE
    trace_model_fence();
#endif
    uart_puts("MODEL_FENCE: model-ordered-512\n");
    return 0;
}

int storage_fence(void)
{
    uint64_t irq;
    int rc = request_enter(&irq);
    if (rc != 0)
        return rc;
    rc = storage_fence_owned();
    request_leave(irq);
    return rc;
}
