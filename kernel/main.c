#include <kernel/buf.h>
#include <kernel/block.h>
#include <kernel/mm.h>
#include <stdint.h>
#include <kernel/arch.h>
#include <kernel/panic.h>
#include <kernel/uart.h>

#ifdef TEST_PAGE
void page_selftest(void);
#endif

#ifdef TEST_PT
void pt_selftest(void);
#endif

#ifdef TEST_ASPACE
void aspace_selftest(void);
#endif

#ifdef TEST_KERNEL_PAGING
void kernel_paging_selftest(void);
#endif

#ifdef TEST_USER_ROUNDTRIP
_Noreturn void user_roundtrip_selftest(void);
#endif

#ifdef TEST_TIMER_PENDING
void timer_pending_selftest(void);
#endif

#ifdef TEST_VIRTIO_PROBE
void virtio_probe_selftest(void);
#endif

#ifdef TEST_BLOCK_READ
void block_read_selftest(void);
#endif

#ifdef TEST_BLOCK_WRITE
void block_write_selftest(void);
#endif

#ifdef TEST_KERNEL_IRQ_RETURN
void kernel_irq_return_selftest(void);
#endif

#if defined(TEST_PLIC) && !defined(TEST_BLOCK_IRQ)
void plic_selftest(void);
#endif

static uint64_t read_sstatus(void)
{
    uint64_t value;
    __asm__ volatile("csrr %0, sstatus"
                     : "=r"(value) : : "memory");
    return value;
}

static void irq_selftest(void)
{
    /*
     * This early test requires every supervisor interrupt source disabled.
     * entry.S clears sie; trap handling is not installed yet.
     */
    uint64_t sources;
    __asm__ volatile("csrr %0, sie" : "=r"(sources));
    if (sources != 0)
        panic("IRQ test requires sie=0");

    uint64_t original = arch_irq_save();

    /* Already-disabled entry and nested save/restore. */
    uint64_t outer = arch_irq_save();
    uint64_t inner = arch_irq_save();
    if (outer != 0 || inner != 0)
        panic("IRQ disabled save failed");

    arch_irq_restore(inner);
    arch_irq_restore(outer);
    if (read_sstatus() & ARCH_SSTATUS_SIE)
        panic("IRQ disabled restore failed");

    /*
     * Temporarily enable global SIE with sie=0:
     * no supervisor interrupt source can be delivered.
     */
    arch_irq_restore(ARCH_SSTATUS_SIE);
    if (!(read_sstatus() & ARCH_SSTATUS_SIE))
        panic("IRQ enable failed");

    outer = arch_irq_save();
    inner = arch_irq_save();
    if (outer != ARCH_SSTATUS_SIE || inner != 0)
        panic("IRQ enabled save failed");

    arch_irq_restore(inner);
    if (read_sstatus() & ARCH_SSTATUS_SIE)
        panic("IRQ nested restore enabled too early");

    arch_irq_restore(outer);
    if (!(read_sstatus() & ARCH_SSTATUS_SIE))
        panic("IRQ outer restore failed");

    arch_irq_restore(original);
    uart_puts("IRQ save/restore selftest: OK\n");
}

void kernel_main(uint64_t hart_id, uint64_t dtb_addr)
{
    arch_trap_init();
    uart_puts("\nLitheOS boot\n");

    if (hart_id != 0)
        panic("expected hart 0");

    uart_puts("Boot hart: 0\n");
    uart_puts("Kernel entered S-mode via OpenSBI\n");
    uart_puts("UART polling output: OK\n");
    block_init();
    binit(); 

    irq_selftest();
#ifdef TEST_KERNEL_TRAP
    uart_puts("TEST: triggering illegal instruction\n");
    __asm__ volatile(".word 0xffffffff" : : : "memory");
    panic("TEST FAILED: illegal instruction returned");
#endif

    page_init(dtb_addr);
    uart_puts("Page allocator initialized\n");
#if defined(TEST_BLOCK_WRITE) && !defined(TEST_BLOCK_PAGING)
    block_write_selftest();
#endif

#if defined(TEST_BLOCK_READ) && !defined(TEST_BLOCK_PAGING)
    block_read_selftest();
#endif

#ifdef TEST_VIRTIO_PROBE
    virtio_probe_selftest();
#endif

#ifdef TEST_TIMER_PENDING
    timer_pending_selftest();
#endif


#ifdef TEST_KERNEL_PAGING
    kernel_paging_selftest();
#endif

#if defined(TEST_BLOCK_WRITE) && defined(TEST_BLOCK_PAGING)
    block_write_selftest();
#endif

#if defined(TEST_BLOCK_READ) && defined(TEST_BLOCK_PAGING)
    block_read_selftest();
#endif

#ifdef TEST_ASPACE
    aspace_selftest();
#endif

#ifdef TEST_PT
    pt_selftest();
#endif

#ifdef TEST_PAGE
    page_selftest();
#endif

#ifdef TEST_PAGE_DOUBLE_FREE
    void *page = page_alloc();
    if (page == 0)
        panic("negative test allocation failed");
    page_free(page);
    uart_puts("TEST: triggering double free\n");
    page_free(page);
    panic("TEST FAILED: double free returned");
#endif

#ifdef TEST_PAGE_INVALID_FREE
    uart_puts("TEST: triggering invalid free\n");
    page_free((void *)(uintptr_t)0x80000000UL);
    panic("TEST FAILED: invalid free returned");
#endif

#ifdef TEST_PANIC
    panic("intentional panic test");
#endif

#ifdef TEST_USER_ROUNDTRIP
    user_roundtrip_selftest();
#endif

#ifdef TEST_KERNEL_IRQ_RETURN
    kernel_irq_return_selftest();
#endif

#if defined(TEST_PLIC) && !defined(TEST_BLOCK_IRQ)
    plic_selftest();
#endif

    uart_puts("Early platform interfaces: OK\n");

    for (;;) {
        __asm__ volatile("wfi");
    }
}
