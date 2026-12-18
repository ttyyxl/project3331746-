#include <stdint.h>
#include <kernel/arch.h>
#include <kernel/mm.h>
#include <kernel/proc.h>
#include <kernel/panic.h>
#include <kernel/uart.h>

/* B-private observation used only by this test. */
extern uint64_t proc_uptime_ticks(void);
#ifdef TEST_TIMER_API_PAGING
void kernel_paging_selftest(void);
#endif

void kernel_main(uint64_t hart, uint64_t dtb)
{
    if (hart != 0 || arch_irq_save() != 0)
        panic("process timer test boot state");
    arch_trap_init();
    page_init(dtb);
    proc_init();
#ifdef TEST_TIMER_API_PAGING
    kernel_paging_selftest();
#endif
    arch_proc_trap_init();
#ifdef TEST_PROC_KERNEL_FAULT
    uart_puts("TEST: process kernel vector illegal instruction\n");
    __asm__ volatile(".word 0xffffffff" : : : "memory");
    panic("TEST FAILED: process kernel fault returned");
#endif


    for (unsigned cycle = 0; cycle < 2; ++cycle) {
        uint64_t before = proc_uptime_ticks();
        arch_timer_init(100000);
        uint64_t start = arch_time_read();
        arch_irq_restore(ARCH_SSTATUS_SIE);
        while (proc_uptime_ticks() - before < 3) {
            if (arch_time_read() - start > 10000000UL)
                panic("process kernel timer timeout");
        }
        if (arch_irq_save() != ARCH_SSTATUS_SIE)
            panic("process timer lost SIE");
        arch_timer_stop();
        uint64_t count = proc_uptime_ticks();
        uint64_t sources;
        __asm__ volatile("csrr %0, sie" : "=r"(sources));
        if (count - before < 3 || sources != 0)
            panic("process timer count/source mismatch");
        start = arch_time_read();
        while (arch_time_read() - start < 200000UL)
            if (proc_uptime_ticks() != count)
                panic("stopped process timer kept ticking");
    }
    uart_puts("Process kernel timer vector and real B callback: OK\n");
    for (;;)
        __asm__ volatile("wfi");
}
