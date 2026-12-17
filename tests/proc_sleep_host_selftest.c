/* Host protocol test: process-state transitions are real; CPU stack switching
 * is simulated by a synchronous arch_context_switch hook, never claimed as
 * RV64 execution evidence. */
#include <setjmp.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

#include <kernel/arch.h>
#include <kernel/mm.h>
#include <kernel/proc.h>
#include <kernel/sync.h>
#include <uapi/errno.h>

#include "../kernel/proc_internal.h"

struct aspace *host_test_aspace_create(void);
void host_set_context_switch_hook(
    void (*hook)(struct context *old, const struct context *next));

static jmp_buf boot_env;
static bool expect_boot_handoff;
static bool simulate_sleep_handoff;
static bool simulate_timed_sleep_handoff;
static bool simulate_mutex_handoff;
static struct context *scheduler_context_seen;
static struct proc *p0;
static struct proc *p1;
static struct spinlock condition_lock;
static int condition_channel;
static int unrelated_channel;
static bool condition_ready;
static struct mutex test_mutex;

static void require(bool ok, const char *message)
{
    if (!ok) {
        fprintf(stderr, "FAIL: %s\n", message);
        abort();
    }
}

static _Noreturn void dummy_entry(struct proc *p)
{
    (void)p;
    for (;;) { }
}

static void prepare(struct proc **out)
{
    struct proc *p = NULL;
    require(proc_reserve_slot(&p) == 0 && p != NULL, "reserve process");
    require(proc_bind_aspace(p, host_test_aspace_create()) == 0,
            "bind process address space");
    require(proc_prepare_first_run(p, &dummy_entry) == 0,
            "prepare first-run context");
    require(proc_publish_runnable(p) == 0, "publish process");
    *out = p;
}

static void start_scheduler(void)
{
    proc_scheduler_start();
}

static void context_switch_probe(struct context *old,
                                 const struct context *next)
{
    require(old != NULL && next != NULL, "context switch operands non-null");
    if (scheduler_context_seen == NULL) {
        scheduler_context_seen = old;
        require(expect_boot_handoff && next == &p0->context,
                "initial boot handoff selects FIFO head");
        longjmp(boot_env, 1);
    }

    require(next == scheduler_context_seen,
            "process handoff targets persistent scheduler context");

    if (simulate_sleep_handoff) {
        struct proc *selected = NULL;
        struct proc *relinquished = NULL;
        require(proc_current() == NULL && p0->state == SLEEPING,
                "sleep publishes SLEEPING and clears current before switch");
        require(proc_schedule_dispatch(&selected) == 0 && selected == p1,
                "sleep hands CPU to the other runnable process");

        spin_lock(&condition_lock);
        proc_wakeup(&unrelated_channel);
        require(p0->state == SLEEPING,
                "unrelated channel does not wake waiter");
        condition_ready = true;
        proc_wakeup(&condition_channel);
        require(p0->state == RUNNABLE,
                "matching channel publishes waiter RUNNABLE");
        spin_unlock(&condition_lock);

        require(proc_schedule_relinquish(&relinquished) == 0 &&
                relinquished == p1,
                "waker yields after publishing condition");
        require(proc_schedule_dispatch(&selected) == 0 && selected == p0,
                "FIFO scheduler resumes awakened process");
        simulate_sleep_handoff = false;
        return;
    }

    if (simulate_timed_sleep_handoff) {
        struct proc *selected = NULL;
        struct proc *relinquished = NULL;
        require(proc_current() == NULL && p0->state == SLEEPING,
                "timed sleep publishes SLEEPING before handoff");
        require(proc_schedule_dispatch(&selected) == 0 && selected == p1,
                "timed sleep hands CPU to the other runnable process");
        proc_tick(false);
        require(p0->state == SLEEPING,
                "timed sleeper remains blocked before its deadline");
        proc_tick(false);
        require(p0->state == RUNNABLE,
                "timed sleeper becomes RUNNABLE at its deadline");
        require(proc_ready_validate() == 0,
                "timed wakeup preserves ready-queue invariants");
        require(proc_schedule_relinquish(&relinquished) == 0 &&
                relinquished == p1,
                "other process yields after timed wakeup");
        require(proc_schedule_dispatch(&selected) == 0 && selected == p0,
                "FIFO scheduler resumes expired timed sleeper");
        simulate_timed_sleep_handoff = false;
        return;
    }

    if (simulate_mutex_handoff) {
        struct proc *selected = NULL;
        struct proc *relinquished = NULL;
        require(proc_current() == NULL && p1->state == SLEEPING,
                "mutex contender sleeps while owner runs");
        require(proc_schedule_dispatch(&selected) == 0 && selected == p0,
                "mutex sleep hands CPU to owner");
        mutex_unlock(&test_mutex);
        require(p1->state == RUNNABLE,
                "mutex unlock wakes sleeping contender");
        require(proc_schedule_relinquish(&relinquished) == 0 &&
                relinquished == p0,
                "mutex owner yields after unlock");
        require(proc_schedule_dispatch(&selected) == 0 && selected == p1,
                "mutex contender resumes in FIFO order");
        simulate_mutex_handoff = false;
        return;
    }

    require(false, "unexpected host context switch");
}

int main(void)
{
    size_t ready = 0;
    struct proc *selected = NULL;

    page_init(0);
    proc_init();
    host_set_context_switch_hook(&context_switch_probe);
    prepare(&p0);
    prepare(&p1);
    require(proc_ready_count(&ready) == 0 && ready == 2,
            "two processes ready before scheduler start");

    expect_boot_handoff = true;
    if (setjmp(boot_env) == 0)
        start_scheduler();
    expect_boot_handoff = false;
    require(proc_current() == p0 && p0->state == RUNNING,
            "scheduler starts first process");

    spin_init(&condition_lock, "condition");
    spin_lock(&condition_lock);
    simulate_sleep_handoff = true;
    proc_sleep(&condition_channel, &condition_lock);
    require(spin_holding(&condition_lock),
            "sleep returns with original condition lock reacquired");
    require(condition_ready && proc_current() == p0 && p0->state == RUNNING,
            "sleep returns only after condition and dispatch");
    require(p1->state == RUNNABLE && proc_ready_validate() == 0,
            "sleep/wakeup preserves queue invariants");
    spin_unlock(&condition_lock);

    proc_tick(false); /* Make a positive base tick for overflow-boundary coverage. */
    uint64_t before_zero_sleep = proc_uptime_ticks();
    require(proc_sleep_ticks(0) == 0 &&
            proc_uptime_ticks() == before_zero_sleep,
            "zero-tick sleep returns immediately without advancing time");
    require(proc_sleep_ticks(UINT64_MAX) == -EOVERFLOW &&
            proc_uptime_ticks() == before_zero_sleep &&
            proc_current() == p0 && p0->state == RUNNING,
            "overflowing sleep deadline is rejected without blocking");
    simulate_timed_sleep_handoff = true;
    require(proc_sleep_ticks(2) == 0,
            "timed sleep returns after two timer ticks");
    require(proc_current() == p0 && p0->state == RUNNING &&
            p1->state == RUNNABLE && proc_ready_validate() == 0,
            "timed sleep resumes the original process with valid queue state");

    mutex_init(&test_mutex, "host-test-mutex");
    mutex_lock(&test_mutex);
#ifdef B_EXIT_LOCKED
    proc_exit(99);
#endif
    require(test_mutex.locked == p0->pid, "first mutex acquisition");
    require(proc_schedule_relinquish(&p0) == 0,
            "owner relinquishes CPU for contender test");
    require(proc_schedule_dispatch(&selected) == 0 && selected == p1,
            "dispatch contender");
    simulate_mutex_handoff = true;
    mutex_lock(&test_mutex);
    require(test_mutex.locked == p1->pid && proc_current() == p1,
            "contender acquires mutex after wakeup");
    mutex_unlock(&test_mutex);
    require(test_mutex.locked == 0 && proc_ready_validate() == 0,
            "mutex unlock leaves valid process state");

    puts("PROC_SLEEP_WAKEUP_TIMED_SLEEP_MUTEX_HOST_SELFTEST: PASS");
    puts("NOTE: scheduler handoff is simulated; RV64/QEMU is required for real stack switching");
    return 0;
}
