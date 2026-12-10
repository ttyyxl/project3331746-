#include <stdint.h>
#include <kernel/arch.h>
#include <kernel/panic.h>
#include <kernel/uart.h>

#define STIE (1UL << 5)
#define SPP (1UL << 8)
#define TIMEBASE 10000000UL

static volatile uint64_t ticks;
static volatile int armed;

_Noreturn void arch_kernel_fault(uint64_t, uint64_t, uint64_t, uint64_t);

void arch_kernel_irq_dispatch(uint64_t cause, uint64_t epc,
                              uint64_t tval, uint64_t status)
{
    if (cause != ((1UL << 63) | 5UL) || !(status & SPP) || !armed)
        arch_kernel_fault(cause, epc, tval, status);

    uint64_t current;
    __asm__ volatile("csrr %0, sstatus" : "=r"(current));
    if (current & ARCH_SSTATUS_SIE)
        panic("nested kernel IRQ unexpectedly enabled");

    arch_set_timer(UINT64_MAX);
    __asm__ volatile("csrc sie, %0" : : "r"(STIE) : "memory");
    ++ticks;
}

extern int kernel_irq_register_probe(volatile uint64_t *done);

void kernel_irq_return_selftest(void)
{
    uint64_t original = arch_irq_save();
    uint64_t sources;
    __asm__ volatile("csrr %0, sie" : "=r"(sources));
    if (original != 0 || sources != 0)
        panic("kernel IRQ test requires disabled interrupts");

    arch_set_timer(UINT64_MAX);
    ticks = 0;
    for (uint64_t expected = 1; expected <= 3; ++expected) {
        armed = 1;
        uint64_t start = arch_time_read();
        arch_set_timer(start + TIMEBASE / 100);
        __asm__ volatile("csrs sie, %0" : : "r"(STIE) : "memory");
        arch_irq_restore(ARCH_SSTATUS_SIE);

        /* Busy wait keeps the timeout observable if delivery fails. */
        while (ticks < expected) {
            if (arch_time_read() - start > TIMEBASE)
                panic("kernel timer IRQ delivery timeout");
        }
        uint64_t restored = arch_irq_save();
        armed = 0;
        if (restored != ARCH_SSTATUS_SIE || ticks != expected)
            panic("kernel IRQ return state mismatch");
        __asm__ volatile("csrr %0, sie" : "=r"(sources));
        if (sources != 0)
            panic("kernel timer source not disabled");
    }
    arch_set_timer(UINT64_MAX);
    arch_irq_restore(original);
    uart_puts("Kernel timer interrupt return: 3 events OK\n");

    ticks = 0;
    armed = 1;
    uint64_t start = arch_time_read();
    arch_set_timer(start + TIMEBASE / 100);
    __asm__ volatile("csrs sie, %0" : : "r"(STIE) : "memory");
    for (;;) {
        uint64_t pending;
        __asm__ volatile("csrr %0, sip" : "=r"(pending));
        if (pending & STIE)
            break;
        if (arch_time_read() - start > TIMEBASE)
            panic("register probe timer pending timeout");
    }
    int mismatch = kernel_irq_register_probe(&ticks);
    uint64_t returned_flags = arch_irq_save();
    armed = 0;
    arch_set_timer(UINT64_MAX);
    __asm__ volatile("csrr %0, sie" : "=r"(sources));
    if (mismatch || ticks != 1 || returned_flags != 0 || sources != 0)
        panic("kernel IRQ register preservation failed");
    arch_irq_restore(original);
    uart_puts("Kernel IRQ registers: 29 GPRs and SP OK\n");
}
