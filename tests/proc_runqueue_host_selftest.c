#include <stdio.h>
#include <stdint.h>

#include <kernel/arch.h>
#include <kernel/proc.h>
#include <kernel/mm.h>
#include <uapi/errno.h>

#include "../kernel/proc_internal.h"

struct aspace *host_test_aspace_create(void);
unsigned host_test_aspace_destroy_count(void);

static struct proc foreign_proc;

static _Noreturn void first_run_entry(struct proc *p)
{
    /* The Host test validates the trampoline target; it never executes it. */
    (void)p;
    for (;;) { }
}

static void require(int ok, const char *message)
{
    if (!ok) {
        fprintf(stderr, "FAIL: %s\n", message);
        __builtin_trap();
    }
}

static void prepare_process(struct proc **out)
{
    struct proc *p = NULL;
    require(proc_reserve_slot(&p) == 0 && p != NULL,
            "reserve process slot");
    struct aspace *as = host_test_aspace_create();
    require(proc_bind_aspace(p, as) == 0,
            "bind process address space before publication");
    require(proc_prepare_first_run(p, &first_run_entry) == 0,
            "initialize B first-run trampoline/context");
    require(p->context.ra == (uint64_t)proc_first_run_entry_address(),
            "context ra points at B first-run trampoline");
    require(p->context.sp == proc_kstack_top(p),
            "first-run stack pointer equals owned stack top");
    require(p->context.sp != 0 && (p->context.sp & 15U) == 0,
            "initialize aligned first-run stack pointer");
    require(p->context.s0 == 0 && p->context.s1 == 0 &&
            p->context.s2 == 0 && p->context.s3 == 0 &&
            p->context.s4 == 0 && p->context.s5 == 0 &&
            p->context.s6 == 0 && p->context.s7 == 0 &&
            p->context.s8 == 0 && p->context.s9 == 0 &&
            p->context.s10 == 0 && p->context.s11 == 0,
            "first-run saved registers are zero initialized");
    *out = p;
}

int main(void)
{
    struct proc *procs[4] = { NULL, NULL, NULL, NULL };
    size_t ready = 99;
    uint64_t free_pages_before;

    page_init(0);
    free_pages_before = page_free_count();
    proc_init();
    require(proc_current() == NULL, "no current process before dispatch");
    require(proc_ready_count(&ready) == 0 && ready == 0,
            "ready queue starts empty");
    require(proc_ready_validate() == 0, "initial scheduler invariant");
    require(proc_publish_runnable(NULL) == -EINVAL,
            "reject null process publication");
    require(proc_publish_runnable(&foreign_proc) == -EINVAL,
            "reject foreign process publication");
    require(proc_ready_count(NULL) == -EINVAL,
            "reject null ready-count output");

    /* An EMBRYO without an address space cannot become schedulable. */
    require(proc_reserve_slot(&procs[0]) == 0, "reserve incomplete embryo");
    require(proc_prepare_first_run(procs[0], &first_run_entry) == -EINVAL,
            "reject first-run preparation before address-space binding");
    require(proc_prepare_first_run(procs[0], NULL) == -EINVAL,
            "reject NULL first-run callback");
    require(proc_publish_runnable(procs[0]) == -EINVAL,
            "reject publication before address-space binding");
    require(procs[0]->state == EMBRYO,
            "failed incomplete publication preserves EMBRYO");
    proc_release_slot(procs[0]);
    procs[0] = NULL;

    for (size_t i = 0; i < 4; i++)
        prepare_process(&procs[i]);

    /* Invalid initial context is rejected without changing ownership/state. */
    uint64_t valid_ra = procs[0]->context.ra;
    uint64_t valid_sp = procs[0]->context.sp;
    procs[0]->context.ra = 0;
    require(proc_publish_runnable(procs[0]) == -EINVAL,
            "reject zero first-run entry");
    procs[0]->context.ra = valid_ra;
    procs[0]->context.sp = valid_sp + 8;
    require(proc_publish_runnable(procs[0]) == -EINVAL,
            "reject misaligned initial stack pointer");
    procs[0]->context.sp = valid_sp;
    procs[0]->context.sp += 4096;
    require(proc_publish_runnable(procs[0]) == -EINVAL,
            "reject initial stack pointer outside owned stack");
    procs[0]->context.sp = valid_sp;
    struct trapframe *valid_tf = procs[0]->trapframe;
    procs[0]->trapframe = (struct trapframe *)(uintptr_t)1;
    require(proc_publish_runnable(procs[0]) == -EINVAL,
            "reject mismatched borrowed trapframe");
    procs[0]->trapframe = valid_tf;
    require(procs[0]->state == EMBRYO,
            "invalid context/borrow rejection preserves EMBRYO");

    for (size_t i = 0; i < 4; i++)
        require(proc_publish_runnable(procs[i]) == 0,
                "publish fully constructed process");

    require(proc_current() == NULL,
            "publication does not claim CPU/current process");
    require(proc_ready_count(&ready) == 0 && ready == 4,
            "four processes appear in ready queue");
    require(proc_ready_validate() == 0,
            "all RUNNABLE PCBs correspond to queue membership");
    for (size_t i = 0; i < 4; i++)
        require(procs[i]->state == RUNNABLE,
                "publication changes EMBRYO to RUNNABLE");
    require(proc_publish_runnable(procs[2]) == -EBUSY,
            "reject duplicate publication of RUNNABLE process");
    require(proc_ready_count(&ready) == 0 && ready == 4,
            "duplicate publication does not duplicate queue entry");

    /* A PCB/queue disagreement must be detected, not silently repaired. */
    procs[1]->state = RUNNING;
    require(proc_ready_validate() == -ECORRUPT,
            "detect RUNNING PCB still present in ready queue");
    procs[1]->state = RUNNABLE;
    uint64_t saved_sp = procs[1]->context.sp;
    procs[1]->context.sp = saved_sp + 8;
    require(proc_ready_validate() == -ECORRUPT,
            "detect invalid initial context on a RUNNABLE PCB");
    procs[1]->context.sp = saved_sp;
    require(proc_ready_validate() == 0,
            "invariant recovers after restoring test mutation");

    /* Construction rollback removes membership and restores EMBRYO. */
    require(proc_unpublish_runnable(procs[2]) == 0,
            "unpublish a not-yet-dispatched process");
    require(procs[2]->state == EMBRYO,
            "rollback restores EMBRYO state");
    require(proc_unpublish_runnable(procs[2]) == -ENOENT,
            "reject repeated unpublish");
    require(proc_ready_count(&ready) == 0 && ready == 3,
            "rollback removes exactly one queue member");
    require(proc_ready_validate() == 0,
            "invariant after rollback");

    require(proc_publish_runnable(procs[2]) == 0,
            "republish after construction rollback");
    require(proc_ready_count(&ready) == 0 && ready == 4,
            "republish restores queue count");

    for (size_t i = 0; i < 4; i++)
        require(proc_unpublish_runnable(procs[i]) == 0,
                "unpublish process before resource rollback");
    require(proc_ready_count(&ready) == 0 && ready == 0,
            "ready queue empty after rollback");
    require(proc_ready_validate() == 0,
            "final scheduler invariant");

    uint64_t empty_irq_flags = arch_irq_save();
    struct proc *empty_selection = NULL;
    require(proc_schedule_dispatch(&empty_selection) == -EAGAIN &&
            empty_selection == NULL,
            "empty scheduler returns EAGAIN without fabricating current");
    arch_irq_restore(empty_irq_flags);

    for (size_t i = 0; i < 4; i++) {
        require(proc_unbind_aspace(procs[i]) == 0,
                "unbind address space after unpublish");
        proc_release_slot(procs[i]);
    }
    require(proc_current() == NULL,
            "no current process was fabricated by state publication");
    require(host_test_aspace_destroy_count() == 4,
            "all four published address spaces destroyed exactly once");
    require(page_free_count() == free_pages_before,
            "all four kernel stack pages returned after rollback");

    struct proc *scheduler_procs[4] = { NULL, NULL, NULL, NULL };
    for (size_t i = 0; i < 4; i++) {
        prepare_process(&scheduler_procs[i]);
        require(proc_publish_runnable(scheduler_procs[i]) == 0,
                "publish scheduler state-machine process");
    }
    require(proc_ready_validate() == 0,
            "scheduler test starts from a valid all-runnable state");

    /* Exercise the scheduler state machine with SIE disabled.  This models
     * the state publication before A's context switch; it does not execute
     * arch_context_switch or claim a real CPU handoff. */
    uint64_t irq_flags = arch_irq_save();
    struct proc *selected = NULL;
    struct proc *relinquished = NULL;
    require(proc_schedule_relinquish(&relinquished) == -EAGAIN &&
            relinquished == NULL,
            "cannot relinquish before a process is running");
    require(proc_schedule_dispatch(&selected) == 0 && selected == scheduler_procs[0],
            "initial dispatch selects oldest runnable process");
    require(proc_current() == scheduler_procs[0] && scheduler_procs[0]->state == RUNNING,
            "dispatch publishes RUNNING/current atomically");
    require(proc_schedule_dispatch(&selected) == -EBUSY && selected == NULL,
            "reject dispatch while a current process exists");
    require(proc_schedule_relinquish(&relinquished) == 0 &&
            relinquished == scheduler_procs[0] && proc_current() == NULL &&
            scheduler_procs[0]->state == RUNNABLE,
            "relinquish clears current and requeues RUNNING process");
    const size_t rr_order[] = {1, 2, 3, 0, 1};
    for (size_t i = 0; i < sizeof(rr_order) / sizeof(rr_order[0]); i++) {
        require(proc_schedule_dispatch(&selected) == 0 &&
                selected == scheduler_procs[rr_order[i]],
                "scheduler dispatch follows FIFO round-robin order");
        require(proc_current() == selected && selected->state == RUNNING,
                "selected process is the unique RUNNING current process");
        require(proc_ready_validate() == 0,
                "scheduler invariant after dispatch");
        require(proc_schedule_relinquish(&relinquished) == 0 &&
                relinquished == selected && proc_current() == NULL,
                "scheduler relinquish returns current to ready queue");
        require(proc_ready_validate() == 0,
                "scheduler invariant after relinquish");
    }
    require(scheduler_procs[0]->context_switches == 2 &&
            scheduler_procs[1]->context_switches == 2 &&
            scheduler_procs[2]->context_switches == 1 &&
            scheduler_procs[3]->context_switches == 1,
            "dispatch increments per-process context-switch counters");
    require(proc_ready_count(&ready) == 0 && ready == 4,
            "scheduler test leaves all processes queued");
    require(proc_ready_validate() == 0,
            "scheduler test leaves a consistent all-runnable state");
    require(proc_unpublish_runnable(scheduler_procs[0]) == -EBUSY,
            "construction rollback is forbidden after first dispatch");
    arch_irq_restore(irq_flags);

    puts("PROC_RUNQUEUE_INTEGRATION_HOST_SELFTEST: PASS");
    return 0;
}
