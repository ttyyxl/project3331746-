#include <stdint.h>
#include <kernel/arch.h>
#include <kernel/panic.h>
#include <kernel/uart.h>

/* Verified from this QEMU configuration's exported DTB.
 * Not a replacement for boot-time DTB parsing.
 */
#define TEST_TIMEBASE_HZ 10000000UL
#define STIP (1UL << 5)

static uint64_t read_pending(void)
{
    uint64_t value;
    __asm__ volatile("csrr %0, sip" : "=r"(value));
    return value;
}

static void wait_pending(int expected)
{
    uint64_t start = arch_time_read();

    while (((read_pending() & STIP) != 0) != expected) {
        if (arch_time_read() - start > TEST_TIMEBASE_HZ)
            panic("timer pending-state timeout");
    }
}

void timer_pending_selftest(void)
{
    uint64_t flags = arch_irq_save();
    uint64_t sources;
    __asm__ volatile("csrr %0, sie" : "=r"(sources));

    if (sources != 0)
        panic("timer test requires all IRQ sources disabled");

    /* Clear any earlier timer event. */
    arch_set_timer(UINT64_MAX);
    wait_pending(0);

    uint64_t start = arch_time_read();
    uint64_t interval = TEST_TIMEBASE_HZ / 100;
    if (start > UINT64_MAX - interval)
        panic("timer deadline overflow");

    arch_set_timer(start + interval);
    wait_pending(1);

    if (arch_time_read() - start < interval)
        panic("timer became pending before deadline");

    arch_set_timer(UINT64_MAX);
    wait_pending(0);

    arch_irq_restore(flags);
    uart_puts("SBI timer pending and cancel selftest: OK\n");
}
