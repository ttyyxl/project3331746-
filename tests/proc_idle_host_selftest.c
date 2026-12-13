/*
 * Host-only idle protocol test. Process state and queue transitions are real;
 * context handoff and the interrupt that wakes WFI are deterministic hooks.
 * This does not emulate RISC-V WFI, trap delivery, or CPU stack switching.
 */
#include <setjmp.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

#include <kernel/arch.h>
#include <kernel/mm.h>
#include <kernel/proc.h>
#include <uapi/errno.h>

#include "../kernel/proc_internal.h"

struct aspace *host_test_aspace_create(void);
void host_set_context_switch_hook(
    void (*hook)(struct context *old, const struct context *next));
void host_set_idle_wait_hook(void (*hook)(void));
unsigned host_idle_wait_count(void);

static jmp_buf handoff_env;
static bool handoff_armed;
static bool sleep_second_on_first_handoff;
static struct context *scheduler_context_seen;
static struct proc *p0;
static struct proc *p1;

static void require(bool condition, const char *message)
{
    if (!condition) {
        fprintf(stderr, "FAIL: %s\n", message);
        abort();
    }
}

static _Noreturn void process_entry(struct proc *p)
{
    (void)p;
    for (;;) { }
}

static void context_switch_probe(struct context *old,
                                 const struct context *next)
{
    require(old != NULL && next != NULL, "context switch operands are non-null");
    if (scheduler_context_seen == NULL) {
        scheduler_context_seen = old;
        require(next == &p0->context,
                "initial dispatch selects the FIFO head");
    } else if (sleep_second_on_first_handoff && old == &p0->context) {
        struct proc *selected = NULL;
        sleep_second_on_first_handoff = false;
        require(next == scheduler_context_seen && p0->state == SLEEPING,
                "first sleeper hands off to scheduler context");
        require(proc_schedule_dispatch(&selected) == 0 && selected == p1,
                "scheduler dispatches the remaining runnable process");
        /* Nested mock handoff: the second process also blocks before return. */
        (void)proc_sleep_ticks(1);
        require(false, "nested sleep unexpectedly returned before wakeup");
    } else {
        require(old == &p1->context &&
                next == scheduler_context_seen,
                "second sleeper hands off to the persistent scheduler context");
    }
    require(handoff_armed, "unexpected context switch");
    longjmp(handoff_env, 1);
}

static void start_scheduler(void)
{
    proc_scheduler_start();
}

static void sleep_only_process(void)
{
    (void)proc_sleep_ticks(1);
}

static void expect_handoff(void (*operation)(void), const char *message)
{
    handoff_armed = true;
    if (setjmp(handoff_env) == 0) {
        operation();
        require(false, message);
    }
    handoff_armed = false;
}

static void simulated_timer_interrupt(void)
{
    size_t ready = 0;
    uint64_t irq_flags = arch_irq_save();
    require((irq_flags & ARCH_SSTATUS_SIE) == 0,
            "idle hook is entered with SIE disabled");
    arch_irq_restore(irq_flags);

    require(proc_current() == NULL && p0->state == SLEEPING &&
            p1->state == SLEEPING,
            "idle begins with no current process and every process sleeping");
    require(proc_ready_count(&ready) == 0 && ready == 0,
            "all processes are asleep before the simulated interrupt");

    /* Models a timer trap arriving after the empty-queue check, at the wait. */
    proc_tick(false);
}

int main(void)
{
    struct procinfo_v1 snapshot[NPROC];
    struct proc *selected = NULL;
    size_t ready = 0;

    page_init(0);
    proc_init();
    host_set_context_switch_hook(&context_switch_probe);
    host_set_idle_wait_hook(&simulated_timer_interrupt);

    require(proc_reserve_slot(&p0) == 0 && p0 != NULL,
            "reserve the first process");
    require(proc_bind_aspace(p0, host_test_aspace_create()) == 0,
            "bind the first process address space");
    require(proc_prepare_first_run(p0, &process_entry) == 0,
            "prepare the first process context");
    require(proc_publish_runnable(p0) == 0,
            "publish the first process");
    require(proc_pid(p0) == 1,
            "the first ordinary process receives PID 1");

    require(proc_reserve_slot(&p1) == 0 && p1 != NULL,
            "reserve the second process");
    require(proc_bind_aspace(p1, host_test_aspace_create()) == 0,
            "bind the second process address space");
    require(proc_prepare_first_run(p1, &process_entry) == 0,
            "prepare the second process context");
    require(proc_publish_runnable(p1) == 0,
            "publish the second process");
    require(proc_pid(p1) == 2,
            "the second ordinary process receives PID 2");

    expect_handoff(start_scheduler,
                   "scheduler start unexpectedly returned through host hook");
    require(proc_current() == p0 && p0->state == RUNNING &&
            p1->state == RUNNABLE,
            "scheduler starts the FIFO head");

    /* Put both processes to sleep before returning to the mocked scheduler. */
    sleep_second_on_first_handoff = true;
    expect_handoff(sleep_only_process,
                   "timed sleep unexpectedly returned before wakeup");
    require(proc_current() == NULL && p0->state == SLEEPING &&
            p1->state == SLEEPING,
            "all processes sleep and current_proc becomes NULL");
    require(proc_ready_count(&ready) == 0 && ready == 0,
            "ready queue is empty while all processes sleep");
    require(proc_ready_validate() == 0,
            "empty-ready-queue sleeping state satisfies scheduler invariants");

    /* This is the same helper the production scheduler calls on -EAGAIN. */
    proc_scheduler_idle_wait();
    require(host_idle_wait_count() == 1,
            "scheduler waits exactly once instead of busy-polling");
    require(proc_uptime_ticks() == 1,
            "the simulated hardware tick advances uptime once");
    require(p0->state == RUNNABLE && p1->state == RUNNABLE &&
            proc_current() == NULL,
            "timer wakeup republishes every sleeper as RUNNABLE");
    require(proc_ready_count(&ready) == 0 && ready == 2,
            "both woken processes are present in the ready queue");
    require(proc_ready_validate() == 0,
            "timer wakeup preserves scheduler invariants");

    /* A non-empty queue must never be put back to sleep. */
    proc_scheduler_idle_wait();
    require(host_idle_wait_count() == 1,
            "idle wait rechecks and skips WFI when work is already ready");

    require(proc_snapshot(snapshot, NPROC) == 2 &&
            snapshot[0].pid == proc_pid(p0) &&
            snapshot[1].pid == proc_pid(p1),
            "idle does not allocate a fake PCB or consume a PID");

    require(proc_schedule_dispatch(&selected) == 0 &&
            selected == p0 && proc_current() == p0 &&
            p0->state == RUNNING && p1->state == RUNNABLE,
            "scheduler can dispatch the FIFO sleeper after idle wakeup");
    require(proc_ready_validate() == 0,
            "final dispatch preserves scheduler invariants");

    for (unsigned cycle = 2; cycle <= 4; ++cycle) {
        sleep_second_on_first_handoff = true;
        expect_handoff(sleep_only_process, "repeat idle handoff");
        proc_scheduler_idle_wait();
        require(host_idle_wait_count() == cycle && proc_uptime_ticks() == cycle,
                "one wake event per idle cycle");
        require(proc_schedule_dispatch(&selected) == 0 && selected == p0 &&
                p1->state == RUNNABLE, "FIFO after repeated wakeup");
    }
    puts("PROC_IDLE_WAIT_HOST_SELFTEST: PASS");
    puts("NOTE: idle interrupt and context handoff are simulated; RV64/QEMU is required for WFI validation");
    return 0;
}
