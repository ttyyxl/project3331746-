#include <kernel/arch.h>
#include <kernel/block.h>
#include <kernel/mm.h>
#include <kernel/panic.h>
#include <kernel/uart.h>
#include <uapi/errno.h>
#include <stdint.h>

static int held, in_irq;
static unsigned locks, unlocks;
static volatile unsigned ticks;
static uint8_t source[512], result[512];
static int allowed(void) { return !in_irq && !held; }
static int acquire(void) {
    if (held) return -EBUSY;
    held = 1; ++locks; return 0;
}
static void release(void) {
    if (!held) panic("runtime lock ownership");
    held = 0; ++unlocks;
}
_Noreturn void arch_kernel_fault(uint64_t, uint64_t, uint64_t, uint64_t);
void arch_kernel_irq_dispatch(uint64_t cause, uint64_t epc,
                              uint64_t tval, uint64_t status)
{
    if (cause != ((1UL << 63) | 5) || !(status & (1UL << 8)))
        arch_kernel_fault(cause, epc, tval, status);
    in_irq = 1;
    if (block_read(2, result) != -EPERM || storage_fence() != -EPERM)
        panic("IRQ disk call accepted");
    arch_set_timer(UINT64_MAX);
    ++ticks;
    in_irq = 0;
}
void block_runtime_poll_hook(void)
{
    uint64_t flags = arch_irq_save();
    if (!held || flags != ARCH_SSTATUS_SIE)
        panic("runtime polling masked IRQs or lost ownership");
    unsigned before = ticks;
    uint64_t start = arch_time_read();
    arch_set_timer(start);
    arch_irq_restore(flags);
    while (ticks == before)
        if (arch_time_read() - start > 10000000UL)
            panic("runtime timer timeout");
}
void kernel_main(uint64_t hart, uint64_t dtb)
{
    if (hart) panic("unexpected hart");
    arch_trap_init();
    page_init(dtb);
    if (block_successful_write_count()) panic("counter before init");
    if (block_init()) panic("runtime block init");
    if (block_successful_write_count()) panic("counter init");
    struct block_runtime_ops ops = {allowed, acquire, release};
    if (block_runtime_enable(&ops) || block_runtime_enable(&ops) != -EBUSY)
        panic("runtime enable");
    uint64_t free_before = page_free_count();
    __asm__ volatile("csrs sie, %0" : : "r"(1UL << 5) : "memory");
    arch_irq_restore(ARCH_SSTATUS_SIE);
    if (block_read(32768, result) != -EINVAL)
        panic("runtime range check");
    for (unsigned i = 0; i < 512; ++i) source[i] = (uint8_t)(i * 7 + 11);
    if (block_successful_write_count()) panic("rejected request counted");
    int rc = block_write_ctx(2, source, TRACE_PHASE_DIRECT_HOME, 0);
#if defined(TEST_BLOCK_TIMEOUT) || defined(TEST_BLOCK_BAD_ID)
#ifdef TEST_BLOCK_TIMEOUT
    if (rc != -ETIMEDOUT) panic("runtime timeout not observed");
#else
    if (rc != -EIO) panic("runtime bad ID not observed");
#endif
    if (block_read(2, result) != -EIO || storage_fence() != -EIO ||
        block_init() != -EIO)
        panic("runtime failure not closed");
#else
    if (rc || block_read(2, result) || storage_fence())
        panic("runtime I/O failed");
    for (unsigned i = 0; i < 512; ++i)
        if (result[i] != source[i]) panic("runtime readback mismatch");
#endif
#if defined(TEST_BLOCK_TIMEOUT) || defined(TEST_BLOCK_BAD_ID)
    if (block_successful_write_count()) panic("failed write counted");
#else
    if (block_successful_write_count() != 1) panic("success/read/fence count");
    if (block_write(3, source) || block_successful_write_count() != 2)
        panic("legacy write not counted");
#endif
    uint64_t flags = arch_irq_save();
    if (flags != ARCH_SSTATUS_SIE || held || locks != unlocks || !ticks ||
        page_free_count() != free_before)
        panic("runtime ownership/IRQ/DMA retention");
    __asm__ volatile("csrw sie, zero" : : : "memory");
    uart_puts("BLOCK_RUNTIME_PROBE: PASS (single caller; timer IRQ; no B mutex claim)\n");
    for (;;) __asm__ volatile("wfi");
}
