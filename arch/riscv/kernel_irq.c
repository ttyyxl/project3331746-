#include <stdint.h>
#include <kernel/arch.h>
#ifdef CONFIG_UART_RX
#include <kernel/uart_rx.h>
#endif
#include <kernel/proc.h>
#include <kernel/panic.h>
#ifdef H2_BOOT_VERIFY
#include <kernel/uart.h>
#endif

_Noreturn void arch_kernel_fault(uint64_t, uint64_t, uint64_t, uint64_t);

#ifdef H2_IRQ_PROBE
volatile uint64_t h2_irq_events;
#endif

void arch_kernel_irq_dispatch(uint64_t cause, uint64_t epc,
                               uint64_t tval, uint64_t status)
{
    uint64_t current;
    __asm__ volatile("csrr %0, sstatus" : "=r"(current));
    if (!(status & (1UL << 8)) || ((status | current) & ARCH_SSTATUS_SIE))
        panic("invalid process kernel trap state");

    if (cause == ((1UL << 63) | 5UL)) {
        /* A acknowledges/rearms before B observes the tick. */
#ifdef H2_IRQ_PROBE
        ++h2_irq_events;
#endif
        arch_timer_rearm();
        proc_tick(false);
#ifdef H2_INIT_PROBE
        extern void init_probe_idle(void);
        init_probe_idle();
#endif
#ifdef H2_BOOT_VERIFY
        static unsigned observed;
        if (observed < 8 && ++observed == 8)
            uart_puts("H2: eight timer ticks OK\n");
#endif
#ifdef H2_IDLE_PROBE
        extern void h2_idle_observe(void);
        h2_idle_observe();
#endif
        __asm__ volatile("csrr %0, sstatus" : "=r"(current));
        if (current & ARCH_SSTATUS_SIE)
            panic("proc_tick returned with SIE enabled");
        return;
    }
#ifdef CONFIG_UART_RX
    if (cause == ((1UL << 63) | 9UL)) {
        uart_external_irq();
        return;
    }
#endif
    arch_kernel_fault(cause, epc, tval, status);
}
