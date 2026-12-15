/*
 * Host test for B's user-tick accounting and deferred round-robin preemption.
 * arch_context_switch is mocked: no claim is made about RV64 trap entry.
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

static jmp_buf handoff_env;
static bool handoff_armed;

static void require(bool condition, const char *message)
{
    if (!condition) {
        fprintf(stderr, "FAIL: %s\n", message);
        abort();
    }
}

static void switch_probe(struct context *old, const struct context *next)
{
    require(old != NULL && next != NULL, "context switch operands");
    require(handoff_armed, "unexpected context switch");
    longjmp(handoff_env, 1);
}

static _Noreturn void dummy_entry(struct proc *p)
{
    (void)p;
    for (;;) { }
}

static struct proc *prepare_process(void)
{
    struct proc *p = NULL;
    require(proc_reserve_slot(&p) == 0 && p != NULL, "reserve process");
    require(proc_bind_aspace(p, host_test_aspace_create()) == 0,
            "bind process address space");
    require(proc_prepare_first_run(p, &dummy_entry) == 0,
            "prepare first-run context");
    require(proc_publish_runnable(p) == 0, "publish process");
    return p;
}

static void handoff(void (*operation)(void))
{
    handoff_armed = true;
    if (setjmp(handoff_env) == 0) {
        operation();
        require(false, "expected scheduler handoff");
    }
    handoff_armed = false;
}

static void start_scheduler(void) { proc_scheduler_start(); }
static void preempt_if_needed(void) { proc_preempt_if_needed(); }

static void sleep_tick(void) { (void)proc_sleep_ticks(1); }

static void user_timer(void)
{
    proc_user_timer_return(proc_current()->trapframe, UINT64_C(1) << 5);
}

int main(int argc, char **argv)
{
    page_init(0);
    proc_init();
    host_set_context_switch_hook(&switch_probe);

    struct proc *p0 = prepare_process();
    struct proc *p1;
    handoff(start_scheduler);
    require(proc_current() == p0 && p0->state == RUNNING,
            "scheduler starts first process");

    if (argc > 1) {
        struct trapframe foreign = {0};
        if (argv[1][0] == 'f') proc_user_timer_return(&foreign, 0);
        if (argv[1][0] == 'k') proc_user_timer_return(p0->trapframe, 256);
        if (argv[1][0] == 's') proc_user_timer_return(p0->trapframe, 2);
        return 8;
    }
    struct proc *single = NULL;
    for (unsigned i = 0; i < PROC_TIME_SLICE_TICKS; ++i) proc_tick(true);
    handoff(preempt_if_needed);
    require(proc_schedule_dispatch(&single) == 0 && single == p0,
            "single CPU-bound process survives quantum expiry");
    proc_tick(true);
    handoff(proc_yield);
    require(proc_schedule_dispatch(&single) == 0 && single == p0,
            "voluntary yield redispatch");
    proc_tick(true);
    handoff(sleep_tick);
    proc_tick(false);
    require(proc_schedule_dispatch(&single) == 0 && single == p0,
            "sleep and wake single process");
    uint64_t initial = p0->user_ticks;
    p1 = prepare_process();
    uint64_t uptime = proc_uptime_ticks();
    for (unsigned i = 0; i + 1 < PROC_TIME_SLICE_TICKS; i++) {
        proc_tick(true);
        require(p0->state == RUNNING && proc_current() == p0,
                "tick accounting does not switch inside timer callback");
        require(p0->user_ticks == initial + i + 1,
                "user tick counter increments once per U-mode tick");
    }
    /* If a request existed here, the unarmed switch probe would fail. */
    proc_preempt_if_needed();

    proc_tick(false);
    require(p0->user_ticks == initial + PROC_TIME_SLICE_TICKS - 1 &&
            proc_uptime_ticks() == uptime + PROC_TIME_SLICE_TICKS,
            "kernel-mode timer advances uptime but not user accounting");

    proc_tick(true);
    require(p0->user_ticks == initial + PROC_TIME_SLICE_TICKS &&
            proc_current() == p0 && p0->state == RUNNING,
            "quantum expiration keeps execution on the current process");

    handoff(preempt_if_needed);
    require(proc_current() == NULL && p0->state == RUNNABLE,
            "deferred preemption relinquishes current process");
    struct proc *selected = NULL;
    require(proc_schedule_dispatch(&selected) == 0 && selected == p1,
            "round-robin preemption selects the next ready process");
    require(proc_current() == p1 && p1->state == RUNNING,
            "next process becomes RUNNING");

    for (unsigned i = 0; i < PROC_TIME_SLICE_TICKS - 1; i++)
        proc_tick(true);
    proc_preempt_if_needed();
    require(p1->state == RUNNING && proc_current() == p1,
            "second process receives a fresh time slice");
    proc_tick(true);
    handoff(preempt_if_needed);
    require(proc_current() == NULL && p1->state == RUNNABLE,
            "second process is preempted after its own quantum");

    require(proc_schedule_dispatch(&selected) == 0 && selected == p0,
            "round-robin queue returns to the first process");
    require(proc_ready_validate() == 0,
            "time-slice transitions preserve scheduler invariants");

    p0->trapframe->epc = 0x8100;
    p0->trapframe->a0 = 17;
    initial = p0->user_ticks;
    uptime = proc_uptime_ticks();
    for (unsigned i = 1; i < PROC_TIME_SLICE_TICKS; ++i)
        user_timer();
    handoff(user_timer);
    require(p0->user_ticks == initial + PROC_TIME_SLICE_TICKS &&
            proc_uptime_ticks() == uptime + PROC_TIME_SLICE_TICKS &&
            p0->trapframe->epc == 0x8100 && p0->trapframe->a0 == 17,
            "return hook accounts once and preserves frame");
    require(proc_schedule_dispatch(&selected) == 0 && selected == p1,
            "return hook schedules peer");
    puts("PROC_TIMESLICE_PREEMPT_HOST_SELFTEST: PASS");
    puts("NOTE: scheduling policy tested with mocked handoff; user-mode timer trap integration requires A");
    return 0;
}
