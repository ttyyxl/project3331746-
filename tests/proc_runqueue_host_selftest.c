#include <stdio.h>
#include <stdint.h>

#include <kernel/proc.h>
#include <kernel/mm.h>
#include <uapi/errno.h>

#include "../kernel/proc_internal.h"

struct aspace *host_test_aspace_create(void);
unsigned host_test_aspace_destroy_count(void);

static struct proc foreign_proc;

static void first_run_entry(void)
{
    /* The Host test validates the saved entry address; it never executes it. */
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
    p->context.ra = (uint64_t)(uintptr_t)&first_run_entry;
    p->context.sp = proc_kstack_top(p);
    require(p->context.sp != 0 && (p->context.sp & 15U) == 0,
            "initialize aligned first-run stack pointer");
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

    puts("PROC_RUNQUEUE_INTEGRATION_HOST_SELFTEST: PASS");
    return 0;
}
