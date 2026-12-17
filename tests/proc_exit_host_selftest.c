/*
 * Host protocol tests for B-owned process exit and deferred stack reclamation.
 * The architecture switch is mocked: this proves state/resource protocol,
 * not real RV64 stack switching or execution of A's assembly.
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
unsigned host_test_aspace_destroy_count(void);
void host_set_context_switch_hook(
    void (*hook)(struct context *old, const struct context *next));

static jmp_buf handoff_env;
static bool handoff_armed;
static struct context *scheduler_context_seen;

static void require(bool ok, const char *message)
{
    if (!ok) {
        fprintf(stderr, "FAIL: %s\n", message);
        abort();
    }
}

static void switch_probe(struct context *old, const struct context *next)
{
    require(old != NULL && next != NULL, "context switch operands");
    if (scheduler_context_seen == NULL)
        scheduler_context_seen = old;
    require(handoff_armed, "unexpected context switch");
    longjmp(handoff_env, 1);
}

static _Noreturn void process_entry(struct proc *p)
{
    (void)p;
    for (;;) { }
}

static struct proc *prepare(void)
{
    struct proc *p = NULL;
    require(proc_reserve_slot(&p) == 0 && p != NULL, "reserve process");
    require(proc_bind_aspace(p, host_test_aspace_create()) == 0,
            "bind owned address space");
    require(proc_prepare_first_run(p, &process_entry) == 0,
            "prepare first-run context");
    require(proc_publish_runnable(p) == 0, "publish process");
    return p;
}

static void handoff(void (*fn)(void))
{
    handoff_armed = true;
    if (setjmp(handoff_env) == 0) {
        fn();
        require(false, "non-returning operation returned");
    }
    handoff_armed = false;
}

static void start(void) { proc_scheduler_start(); }
static void exit_status_23(void) { proc_exit(23); }
static void fault_reason_7(void) { proc_fault(7); }

int main(void)
{
    page_init(0);
    proc_init();
    host_set_context_switch_hook(&switch_probe);

    struct proc *p0 = prepare();
    struct proc *p1 = prepare();
    uint64_t pages_before_exit = page_free_count();
    unsigned destroys_before_exit = host_test_aspace_destroy_count();

    handoff(start);
    require(proc_current() == p0 && p0->state == RUNNING,
            "scheduler dispatches first process");

    handoff(exit_status_23);
    require(proc_current() == NULL && p0->state == ZOMBIE &&
            p0->exit_status == 23,
            "exit publishes ZOMBIE and preserves status");
    require(p0->kstack != NULL && p0->aspace != NULL,
            "resources are not freed on the exiting process stack");

    proc_scheduler_reap_exited();
#ifdef B_PHASE3
    require(p0->state == UNUSED && p0->pid == -1 && !p0->kstack &&
            !p0->aspace && !p0->trapframe && !proc_lookup_pid(1),
            "INIT slot and resources retired after scheduler handoff");
    proc_scheduler_reap_exited();
#else
    require(p0->state == ZOMBIE && p0->pid > 0 &&
            p0->exit_status == 23 && p0->kstack == NULL &&
            p0->aspace == NULL && p0->trapframe == NULL,
            "scheduler reclaims execution resources but retains zombie PCB");
#endif
    require(page_free_count() == pages_before_exit + 1,
            "kernel stack page freed after scheduler handoff");
    require(host_test_aspace_destroy_count() == destroys_before_exit + 1,
            "address space destroyed after scheduler handoff");

    struct proc *selected = NULL;
    require(proc_schedule_dispatch(&selected) == 0 && selected == p1,
            "remaining runnable process is dispatched");
    handoff(fault_reason_7);
    require(p1->state == ZOMBIE && p1->exit_status == 0x107,
            "fault encodes status as 0x100 plus reason");
    proc_scheduler_reap_exited();
    require(p1->state == ZOMBIE && p1->kstack == NULL &&
            p1->aspace == NULL,
            "fault path also defers resource reclamation safely");
    require(proc_ready_validate() == 0,
            "ready queue invariants hold with retained zombies");

    puts("PROC_EXIT_DEFERRED_REAP_HOST_SELFTEST: PASS");
    puts("NOTE: mocked context handoff; RV64/QEMU validation remains required");
    return 0;
}
