#include <stdint.h>
#include <kernel/arch.h>
#include <kernel/panic.h>

struct sbi_result {
    long error;
    long value;
};

static struct sbi_result sbi_call(long extension, long function,
                                  uint64_t argument)
{
    register unsigned long a0 __asm__("a0") = argument;
    register unsigned long a1 __asm__("a1") = 0;
    register unsigned long a6 __asm__("a6") = function;
    register unsigned long a7 __asm__("a7") = extension;

    __asm__ volatile(
        "ecall"
        : "+r"(a0), "+r"(a1)
        : "r"(a6), "r"(a7)
        : "memory"
    );

    return (struct sbi_result){(long)a0, (long)a1};
}

uint64_t arch_time_read(void)
{
    uint64_t value;
    __asm__ volatile("rdtime %0" : "=r"(value) : : "memory");
    return value;
}

void arch_set_timer(uint64_t deadline)
{
    /* SBI v0.2 BASE probe_extension(TIME). */
    struct sbi_result probe = sbi_call(0x10, 3, 0x54494d45);
    if (probe.error != 0 || probe.value == 0)
        panic("SBI TIME extension unavailable");

    struct sbi_result result = sbi_call(0x54494d45, 0, deadline);
    if (result.error != 0)
        panic("SBI set_timer failed");
}

static uint64_t timer_interval;
static int timer_active;

static void require_timer_irqs_off(void)
{
    uint64_t status;
    __asm__ volatile("csrr %0, sstatus" : "=r"(status) : : "memory");
    if (status & ARCH_SSTATUS_SIE)
        panic("timer policy requires SIE off");
}

void arch_timer_rearm(void)
{
    require_timer_irqs_off();
    if (!timer_active)
        panic("timer rearm before initialization");
    uint64_t now = arch_time_read();
    if (timer_interval > UINT64_MAX - now)
        panic("timer deadline overflow");
    arch_set_timer(now + timer_interval);
}

void arch_timer_init(uint64_t interval_ticks)
{
    require_timer_irqs_off();
    if (interval_ticks == 0 || timer_active)
        panic("invalid timer initialization");
    timer_interval = interval_ticks;
    timer_active = 1;
    arch_timer_rearm();
    __asm__ volatile("csrs sie, %0" : : "r"(1UL << 5) : "memory");
}

void arch_timer_stop(void)
{
    require_timer_irqs_off();
    __asm__ volatile("csrc sie, %0" : : "r"(1UL << 5) : "memory");
    arch_set_timer(UINT64_MAX);
    timer_active = 0;
    timer_interval = 0;
}
