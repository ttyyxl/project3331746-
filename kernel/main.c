#include <kernel/mm.h>
#include <kernel/block.h>
#include <kernel/buf.h>
#include <stdint.h>
#include <kernel/arch.h>
#include <kernel/panic.h>
#include <kernel/uart.h>
#ifdef B_C_FS_MOUNT
#include <kernel/fs.h>
#include <kernel/sync.h>
#include <kernel/proc.h>
#ifdef CONFIG_UART_RX
#include <kernel/uart_rx.h>
#endif
static struct mutex block_io_mutex;
static int block_io_allowed(void) { return spin_can_sleep() && proc_current() != NULL; }
static int block_io_lock(void) { mutex_lock(&block_io_mutex); return 0; }
static void block_io_unlock(void) { mutex_unlock(&block_io_mutex); }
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
#ifdef B_C_FS_MOUNT
        if (fs_init() || !fs_root() || !fs_isdir(fs_root()))
            panic("filesystem mount failed");
#endif
        uart_puts("HB1: block and buffer cache ready\n");
    } else {
        uart_puts("HB1: block device unavailable\n");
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
#ifdef B_C_FS_MOUNT
    mutex_init(&block_io_mutex, "block");
    const struct block_runtime_ops ops = {
        block_io_allowed, block_io_lock, block_io_unlock
    };
    if (block_runtime_enable(&ops)) panic("block runtime enable failed");
#ifdef CONFIG_UART_RX
    uart_rx_init();
#endif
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
            if (mask != (1UL << 5))
                panic("H2 boot: STIE");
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
