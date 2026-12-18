#include <kernel/proc.h>
#include <stdint.h>
#include <kernel/arch.h>
#include <kernel/mm.h>
#include <kernel/panic.h>
#include <kernel/uart.h>

extern void arch_kernel_irq_entry(void);
_Noreturn void arch_kernel_fault(uint64_t, uint64_t, uint64_t, uint64_t);
#ifdef TEST_TIMER_API_PAGING
void kernel_paging_selftest(void);
#endif

static volatile unsigned ticks;
/* B-private counter accessor used only by this integration test. */
extern uint64_t proc_uptime_ticks(void);


/* Test wrapper calls the real fixed-version B proc_tick(false). */
static void test_tick(void)
{
    uint64_t status, pending;
    __asm__ volatile("csrr %0, sstatus" : "=r"(status));
    __asm__ volatile("csrr %0, sip" : "=r"(pending));
    if ((status & ARCH_SSTATUS_SIE) || (pending & (1UL << 5)))
        panic("tick callback before timer acknowledgement");
    proc_tick(false);
    ++ticks;
}

void arch_kernel_irq_dispatch(uint64_t cause, uint64_t epc,
                              uint64_t tval, uint64_t status)
{
    if (cause != ((1UL << 63) | 5UL) || !(status & (1UL << 8)))
        arch_kernel_fault(cause, epc, tval, status);
    arch_timer_rearm();
    test_tick();
    if (ticks == 3)
        arch_timer_stop();
}

void kernel_main(uint64_t hart, uint64_t dtb)
{
    if (hart != 0 || arch_irq_save() != 0)
        panic("timer API test boot state");
    arch_trap_init();
    page_init(dtb);
    proc_init();
#ifdef TEST_TIMER_API_PAGING
    kernel_paging_selftest();
#endif
    __asm__ volatile("csrw stvec, %0"
                     : : "r"((uintptr_t)arch_kernel_irq_entry) : "memory");

    /* Fixed QEMU timebase: 10MHz; 100000 ticks = 10ms. */
    for (unsigned cycle = 0; cycle < 2; ++cycle) {
        ticks = 0;
        arch_timer_init(100000);
        uint64_t start = arch_time_read();
        arch_irq_restore(ARCH_SSTATUS_SIE);
        while (ticks < 3) {
            if (arch_time_read() - start > 10000000UL)
                panic("timer API delivery timeout");
        }
        if (arch_irq_save() != ARCH_SSTATUS_SIE)
            panic("timer API lost global interrupt state");
        uint64_t sources;
        __asm__ volatile("csrr %0, sie" : "=r"(sources));
        if (sources != 0 || ticks != 3)
            panic("timer stop source/count mismatch");

        /* A stopped timer must not keep becoming pending. */
        start = arch_time_read();
        while (arch_time_read() - start < 200000UL) {
            uint64_t pending;
            __asm__ volatile("csrr %0, sip" : "=r"(pending));
            if (pending & (1UL << 5))
                panic("stopped timer became pending");
        }
    }
    if (proc_uptime_ticks() != 6)
        panic("real B tick count mismatch");
    uart_puts("Real B proc_tick(false): 6 timer events OK\n");
    uart_puts("Timer API init/rearm/stop/restart: 6 events OK\n");
    for (;;)
        __asm__ volatile("wfi");
}
