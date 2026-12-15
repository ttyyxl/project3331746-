#include <kernel/arch.h>
#include <kernel/mm.h>
#include <kernel/panic.h>
#include <kernel/proc.h>
#include <kernel/uart.h>
#include "../kernel/proc_internal.h"

extern volatile uint64_t h2_irq_events;
extern int kernel_irq_register_probe(volatile uint64_t *done);
void kernel_paging_selftest(void);

static void verify_vector(uint64_t sources)
{
    uint64_t vector, mask;
    __asm__ volatile("csrr %0, stvec" : "=r"(vector));
    __asm__ volatile("csrr %0, sie" : "=r"(mask));
    if (vector != (uintptr_t)arch_kernel_irq_entry || mask != sources || arch_irq_save())
        panic("bad kernel vector or IRQ mask");
}

void kernel_main(uint64_t hart, uint64_t dtb)
{
    if (hart || arch_irq_save())
        panic("unexpected boot state");
    arch_trap_init();
    verify_vector(0);
    page_init(dtb);
#ifdef H2_IRQ_PAGING
    kernel_paging_selftest();
#endif
    proc_init();
    if (proc_uptime_ticks() || h2_irq_events)
        panic("nonzero initial ticks");
#ifdef H2_IRQ_FAULT
    /* Exercise the out-of-line restore path before the deliberate fault. */
    arch_kernel_vector_restore();
    verify_vector(0);
    uart_puts("H2: deliberate illegal instruction\n");
    __asm__ volatile(".word 0" : : : "memory");
    panic("illegal instruction returned");
#endif
    const uint64_t period = 100000;
    arch_timer_init(period);
    arch_kernel_vector_restore();
    verify_vector(1UL << 5);
    if (kernel_irq_register_probe(&h2_irq_events) || arch_irq_save())
        panic("IRQ register preservation");
    uart_puts("H2: IRQ register probe OK\n");
    uint64_t start = arch_time_read();
    uint64_t before = h2_irq_events;
    arch_irq_restore(ARCH_SSTATUS_SIE);
    while (h2_irq_events - before < 5) {
        if (arch_time_read() - start > 20000000UL)
            panic("periodic IRQ timeout");
    }
    if (arch_irq_save() != ARCH_SSTATUS_SIE)
        panic("sret did not restore SIE");
    arch_timer_stop();
    verify_vector(0);
    uint64_t seen = h2_irq_events;
    if (!before || proc_uptime_ticks() != seen)
        panic("B tick count mismatch");
    start = arch_time_read();
    arch_irq_restore(ARCH_SSTATUS_SIE);
    while (arch_time_read() - start < 2 * period) { }
    if (arch_irq_save() != ARCH_SSTATUS_SIE || h2_irq_events != seen ||
        proc_uptime_ticks() != seen)
        panic("unexpected tick after stop");
    uart_puts("H2: periodic IRQ and B ticks 1:1 OK\n");
    uart_puts("H2: timer stop OK\n");
    for (;;)
        __asm__ volatile("wfi");
}
