/*
 * Host-only scheduler protocol test.  arch_context_switch is a longjmp probe:
 * it verifies B's state transitions and handoff arguments, not CPU registers,
 * stack switching, or execution of the A assembly implementation.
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
static struct context *scheduler_context_seen;
static struct context *last_old;
static const struct context *last_next;

static void require(bool condition, const char *message)
{
    if (!condition) {
        fprintf(stderr, "FAIL: %s\n", message);
        abort();
    }
}

static void context_switch_probe(struct context *old,
                                 const struct context *next)
{
    require(old != NULL && next != NULL, "non-null context switch operands");
    if (scheduler_context_seen == NULL)
        scheduler_context_seen = old;
    last_old = old;
    last_next = next;
    require(handoff_armed, "unexpected context switch");
    longjmp(handoff_env, 1);
}

static _Noreturn void process_entry(struct proc *p)
{
    (void)p;
    for (;;) { }
}

static void prepare_process(struct proc **out)
{
    struct proc *p = NULL;
    require(proc_reserve_slot(&p) == 0 && p != NULL, "reserve process");
    struct aspace *as = host_test_aspace_create();
    require(proc_bind_aspace(p, as) == 0, "bind address space");
    require(proc_prepare_first_run(p, &process_entry) == 0,
            "prepare first-run context");
    require(proc_publish_runnable(p) == 0, "publish process");
    *out = p;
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

static void start_scheduler(void)
{
    proc_scheduler_start();
}

static void yield_current(void)
{
    proc_yield();
}

int main(void)
{
    struct proc *p0 = NULL;
    struct proc *p1 = NULL;
    struct proc *selected = NULL;
    size_t ready = 0;

    page_init(0);
    proc_init();
    host_set_context_switch_hook(&context_switch_probe);
    prepare_process(&p0);
    prepare_process(&p1);
    require(proc_ready_count(&ready) == 0 && ready == 2,
            "two processes are ready before scheduler start");

    expect_handoff(start_scheduler, "scheduler start unexpectedly returned");
    require(scheduler_context_seen != NULL &&
            last_old == scheduler_context_seen &&
            last_next == &p0->context,
            "scheduler starts the FIFO head from the boot context");
    require(proc_current() == p0 && p0->state == RUNNING &&
            p1->state == RUNNABLE,
            "first dispatch publishes exactly one RUNNING process");
    require(proc_ready_validate() == 0,
            "invariants hold after initial scheduler handoff");

    expect_handoff(yield_current, "yield unexpectedly returned through mock");
    require(last_old == &p0->context && last_next == scheduler_context_seen,
            "yield saves process context and targets scheduler context");
    require(proc_current() == NULL && p0->state == RUNNABLE,
            "yield clears current and requeues old process");
    require(proc_ready_count(&ready) == 0 && ready == 2 &&
            proc_ready_validate() == 0,
            "yield preserves both runnable processes");

    require(proc_schedule_dispatch(&selected) == 0 && selected == p1,
            "scheduler chooses the other process before the yielded process");
    require(proc_current() == p1 && p1->state == RUNNING,
            "manual host dispatch publishes second process");
    expect_handoff(yield_current, "second yield unexpectedly returned through mock");
    require(last_old == &p1->context && last_next == scheduler_context_seen,
            "second process also yields to the same scheduler context");
    require(proc_current() == NULL && p1->state == RUNNABLE &&
            proc_ready_validate() == 0,
            "second yield preserves process/queue invariants");

    require(proc_schedule_dispatch(&selected) == 0 && selected == p0,
            "FIFO order returns to the first yielded process");
    require(proc_current() == p0 && p0->state == RUNNING &&
            p0->context_switches == 2 && p1->context_switches == 1,
            "dispatch counters follow actual scheduler selections");

    puts("PROC_SCHEDULER_HANDOFF_HOST_SELFTEST: PASS");
    puts("NOTE: mock handoff only; RV64/QEMU is required for real CPU switching");
    return 0;
}
