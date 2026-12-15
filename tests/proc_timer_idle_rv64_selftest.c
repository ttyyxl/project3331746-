/*
 * RV64/QEMU integration test for B's scheduler idle + timed-sleep wakeup.
 *
 * Real components:
 *   - A2 17058f0 supervisor timer API and kernel IRQ entry/return
 *   - A2 17058f0 context_switch.S and linker/boot/IRQ support
 *   - A2 17058f0 page allocator
 *   - B's production proc.c, runqueue.c and sync.c
 *
 * Deliberately test-local: the process address-space getter/destructor pair.
 * This test does not claim to validate A's address-space teardown; that is
 * covered by the separate A/B real-aspace evidence supplied by A.
 */
#include <stdbool.h>
#include <stdint.h>

#include <kernel/arch.h>
#include <kernel/mm.h>
#include <kernel/panic.h>
#include <kernel/proc.h>
#include <kernel/uart.h>

#include "../kernel/proc_internal.h"

static struct {
    struct trapframe tf;
    bool active;
} test_aspace;

static volatile uint64_t timer_irq_count;
static uint64_t free_before;
enum { ROUNDS = 3 };
static struct proc *sleeping_proc;

struct trapframe *as_trapframe(struct aspace *as)
{
    if (as != (struct aspace *)&test_aspace || !test_aspace.active)
        return NULL;
    return &test_aspace.tf;
}

void as_destroy(struct aspace *as)
{
    if (as != (struct aspace *)&test_aspace || !test_aspace.active)
        panic("timer-idle test: unexpected address-space destroy");
    test_aspace.active = false;
}

_Noreturn void arch_kernel_fault(uint64_t cause, uint64_t epc,
                                uint64_t tval, uint64_t status);

void arch_kernel_irq_dispatch(uint64_t cause, uint64_t epc,
                              uint64_t tval, uint64_t status)
{
    const uint64_t supervisor_timer = (1UL << 63) | 5UL;
    const uint64_t supervisor_previous = 1UL << 8;

    if (cause != supervisor_timer || !(status & supervisor_previous))
        arch_kernel_fault(cause, epc, tval, status);
    if (timer_irq_count > ROUNDS || proc_current() != NULL)
        panic("timer-idle test: unexpected extra timer interrupt");

    /* A2's contract requires rearm before B's tick callback. */
    arch_timer_rearm();
    proc_tick(false);
    timer_irq_count++;
    if (timer_irq_count == ROUNDS + 1) {
        arch_timer_stop();
        if (test_aspace.active || sleeping_proc->state != ZOMBIE ||
            sleeping_proc->kstack || page_free_count() != free_before)
            panic("last process not reaped on scheduler stack");
        uart_puts("B_P2_05B_LAST_EXIT: OK\n");
        uart_puts("B_P2_05B_TIMER_IDLE: PASS\n");
    }
}

static _Noreturn void sleeping_kernel_thread(struct proc *self)
{
    if (self != sleeping_proc || proc_current() != self ||
        self->state != RUNNING)
        panic("timer-idle test: process did not start RUNNING");

    uart_puts("B_P2_05B_SLEEP: ENTER\n");
    for (unsigned i = 1; i <= ROUNDS; ++i) {
        if (proc_sleep_ticks(1) != 0)
            panic("timer-idle test: proc_sleep_ticks failed");

        /* Reaching here requires timer tick -> RUNNABLE -> scheduler dispatch. */
        if (proc_current() != self || self->state != RUNNING)
            panic("timer-idle test: sleeper resumed without RUNNING state");
        if (proc_uptime_ticks() != i || timer_irq_count != i)
            panic("timer-idle test: hardware tick/wakeup count mismatch");
    }
    uart_puts("B_P2_05B_REPEAT: OK\n");
    proc_exit(0);
}

void kernel_main(uint64_t hart_id, uint64_t dtb_addr)
{
    struct proc *p = NULL;

    if (hart_id != 0)
        panic("timer-idle test requires hart 0");

    arch_trap_init();
    page_init(dtb_addr);
    proc_init();

    free_before = page_free_count();
    test_aspace.active = true;
    if (proc_reserve_slot(&p) != 0 || p == NULL)
        panic("timer-idle test: reserve process failed");
    sleeping_proc = p;
    if (proc_bind_aspace(p, (struct aspace *)&test_aspace) != 0)
        panic("timer-idle test: bind test address space failed");
    if (proc_prepare_first_run(p, sleeping_kernel_thread) != 0)
        panic("timer-idle test: prepare process context failed");
    if (proc_publish_runnable(p) != 0)
        panic("timer-idle test: publish process failed");

    uart_puts("A2_REAL_TIMER_IDLE_TEST: START\n");
    /* QEMU virt timebase is 10 MHz; 100000 ticks is approximately 10 ms. */
    arch_timer_init(100000);
    proc_scheduler_start();
}
