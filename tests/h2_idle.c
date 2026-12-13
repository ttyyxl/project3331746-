#include <kernel/arch.h>
#include <kernel/mm.h>
#include <kernel/panic.h>
#include <kernel/proc.h>
#include <kernel/uart.h>
#include "../kernel/proc_internal.h"

void kernel_paging_selftest(void);
static struct proc *worker;
static uint64_t baseline;
static volatile uint64_t events;
static const unsigned delays[] = {1, 2, 3};

/* Observe after the production handler has rearmed and delivered one tick. */
void h2_idle_observe(void)
{
    uint64_t n = ++events;
    if (arch_irq_save() || proc_current() || proc_uptime_ticks() != n)
        panic("H2 idle: unexpected IRQ context or tick count");
    if (n <= 6) {
        if (worker->state != ((n == 1 || n == 3 || n == 6) ? RUNNABLE : SLEEPING))
            panic("H2 idle: unexpected wake deadline");
        return;
    }
    arch_timer_stop();
    if (n != 7 || worker->state != ZOMBIE || worker->kstack ||
        worker->aspace || worker->trapframe || page_free_count() != baseline)
        panic("H2 idle: exit cleanup failed");
    uart_puts("H2: real aspace and stack reclaimed OK\n");
    uart_puts("H2: idle 7 IRQs and 7 B ticks OK\n");
}

static _Noreturn void sleeper(struct proc *p)
{
    uint64_t deadline = 0;
    if (p != worker || proc_current() != p || p->state != RUNNING || !p->aspace ||
        !p->trapframe || p->trapframe != as_trapframe(p->aspace))
        panic("H2 idle: first run");
    for (unsigned i = 0; i < 3; ++i) {
        deadline += delays[i];
        if (proc_sleep_ticks(delays[i]) || proc_current() != p || p->state != RUNNING ||
            events != deadline || proc_uptime_ticks() != deadline || p->user_ticks)
            panic("H2 idle: sleep resume");
    }
    uart_puts("H2: sleep 1/2/3 ticks OK\n");
    proc_exit(0);
}

void kernel_main(uint64_t hart, uint64_t dtb)
{
    struct aspace *as = NULL;
    if (hart || arch_irq_save())
        panic("H2 idle: bad boot");
    arch_trap_init();
    page_init(dtb);
#ifdef H2_IDLE_PAGING
    kernel_paging_selftest();
#endif
    proc_init();
    baseline = page_free_count();
    if (proc_reserve_slot(&worker) || !worker || as_create(&as) || !as ||
        proc_bind_aspace(worker, as) || proc_prepare_first_run(worker, sleeper) ||
        proc_publish_runnable(worker) || page_free_count() >= baseline)
        panic("H2 idle: setup");
    arch_timer_init(100000);
    arch_kernel_vector_restore();
    proc_scheduler_start();
}
