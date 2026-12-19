#include <kernel/mm.h>
#include <kernel/block.h>
#include <kernel/buf.h>
#include <stdint.h>
#include <kernel/arch.h>
#include <kernel/panic.h>
#include <kernel/uart.h>
#ifdef CONFIG_UART_RX
#include <kernel/uart_rx.h>
#endif
#if defined(B_C_FS) || defined(B_C_FS_PROBE)
#include <kernel/fs.h>
#endif

#ifdef BC_FS_REGRESSION
void bc_fs_regression_run(void);
#endif

#ifdef H2_BOOT
#include <kernel/proc.h>
#include <kernel/init.h>
void kernel_paging_selftest(void);
#endif

#ifdef TEST_PAGE
void page_selftest(void);
#endif

#ifdef TEST_PT
void pt_selftest(void);
#endif

#ifdef TEST_ASPACE
void aspace_selftest(void);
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
    uart_puts("\nLitheOS boot\n");

    if (hart_id != 0)
        panic("expected hart 0");

    uart_puts("Boot hart: 0\n");
    uart_puts("Kernel entered S-mode via OpenSBI\n");
    uart_puts("UART polling output: OK\n");

    irq_selftest();
    page_init(dtb_addr);
#ifdef H2_BOOT
    arch_trap_init();
    kernel_paging_selftest();
    proc_init();
#endif
    int disk_status = block_init();
    if (disk_status == 0) {
        binit();
        uart_puts("HB1: block and buffer cache ready\n");
#if defined(B_C_FS) || defined(B_C_FS_PROBE)
#ifdef JOURNAL_VERIFY
        extern _Noreturn void journal_verify(void);
        journal_verify();
#endif
        if (fs_init() != 0)
            panic("B/C FS: fs_init rejected disk image");
        struct inode *root = fs_root();
        if (root == NULL || !fs_isdir(root))
            panic("B/C FS: root inode initialization failed");
        uart_puts("B/C FS: root inode loaded from disk PASS\n");
#ifdef BC_FS_REGRESSION
        bc_fs_regression_run();
#endif
#endif
    } else {
#if defined(B_C_FS) || defined(B_C_FS_PROBE)
        panic("B/C FS: block device initialization failed");
#else
        uart_puts("HB1: block device unavailable\n");
#endif
    }
    uart_puts("Page allocator initialized\n");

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

    uart_puts("Early platform interfaces: OK\n");

#ifdef H2_BOOT
#ifdef CONFIG_UART_RX
    /* Console 集成：必须晚于 block_init（其前置要求 sie==0）。 */
    uart_rx_init();
#endif
#ifdef C_FILES_VERIFY
    extern _Noreturn void c_files_verify(void);
    c_files_verify();
#endif
#ifdef FS_LOCK_VERIFY
    extern _Noreturn void fs_lock_verify(void);
    fs_lock_verify();
#endif
    init_boot_start();
    arch_kernel_vector_restore();
    arch_timer_init(100000);
#ifdef H2_BOOT_VERIFY
    if (disk_status == 0) {
        static uint8_t sector[512];
        for (unsigned i = 0; i < 2; ++i) {
            uint64_t flags = i ? ARCH_SSTATUS_SIE : 0;
            arch_irq_restore(flags);
            if (block_read(1, sector) != 0 || (read_sstatus() & ARCH_SSTATUS_SIE) != flags)
                panic("H2 boot: read or SIE");
            (void)arch_irq_save();
            uint64_t mask;
            __asm__ volatile("csrr %0, sie" : "=r"(mask));
            uint64_t expected_sources = 1UL << 5;
#ifdef CONFIG_UART_RX
            expected_sources |= 1UL << 9;
#endif
            if (mask != expected_sources)
                panic("H2 boot: configured IRQ sources");
            uint32_t crc = 0xffffffffU;
            for (unsigned j = 0; j < sizeof sector; ++j) {
                crc ^= sector[j];
                for (unsigned k = 0; k < 8; ++k)
                    crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320U : 0);
            }
            if ((~crc) != H2_SECTOR_CRC)
                panic("H2 boot: sector CRC");
            sector[0] ^= 1;
        }
        uart_puts("H2: timer disk read and SIE OK\n");
    }
#endif
    uart_puts("H2: starting scheduler\n");
    proc_scheduler_start();
#else
    for (;;) {
        __asm__ volatile("wfi");
    }
#endif
}
