/*
 * Host protocol coverage for B's fork/wait implementation.
 * A2 as_clone/copyout and architecture first-user-return are explicitly
 * replaced by test doubles in proc_kstack_host_support.c.  This does not
 * claim real page-table copying, user-mode return, or RV64 stack switching.
 */
#include <setjmp.h>
#include <stdbool.h>
#include <stdint.h>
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
void host_set_as_clone_failure(bool fail);
void host_fail_next_clone_binding(void);
unsigned host_test_aspace_destroy_count(void);
int32_t host_get_user_status(void);

static jmp_buf handoff_env;
static bool handoff_armed;
static int32_t exit_status_to_use;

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

static struct proc *prepare_parent(void)
{
    struct proc *p = NULL;
    require(proc_reserve_slot(&p) == 0 && p != NULL, "reserve parent");
    struct aspace *as = host_test_aspace_create();
    require(proc_bind_aspace(p, as) == 0, "bind parent address space");
    struct trapframe *tf = as_trapframe(as);
    require(tf != NULL, "parent trapframe exists");
    tf->kernel_satp = UINT64_C(0x11111111);
    tf->kernel_sp = UINT64_C(0x22222222);
    tf->kernel_trap = UINT64_C(0x33333333);
    tf->kernel_hartid = UINT64_C(0x44444444);
    tf->epc = UINT64_C(0x80001234);
    tf->ra = UINT64_C(0x101);
    tf->sp = UINT64_C(0x202);
    tf->a0 = UINT64_C(0x303);
    tf->a1 = UINT64_C(0x404);
    tf->a7 = UINT64_C(0x505);
    p->name[0] = 'p';
    p->name[1] = 'a';
    p->name[2] = 'r';
    p->name[3] = 'e';
    p->name[4] = 'n';
    p->name[5] = 't';
    require(proc_prepare_first_run(p, &dummy_entry) == 0,
            "prepare parent first-run context");
    require(proc_publish_runnable(p) == 0, "publish parent");
    return p;
}

static void handoff(void (*operation)(void))
{
    handoff_armed = true;
    if (setjmp(handoff_env) == 0) {
        operation();
        require(false, "expected non-returning scheduler handoff");
    }
    handoff_armed = false;
}

static void start_scheduler(void) { proc_scheduler_start(); }
static void exit_current(void) { proc_exit(exit_status_to_use); }
static void wait_until_child_exits(void)
{
    (void)proc_wait(0);
}

static void exit_selected_child(struct proc *parent, pid_t child_pid,
                                int32_t status)
{
    struct proc *old = NULL;
    struct proc *selected = NULL;
    require(proc_schedule_relinquish(&old) == 0 && old == parent,
            "parent yields to child");
    require(proc_schedule_dispatch(&selected) == 0 &&
            selected != NULL && selected != parent &&
            selected->pid == child_pid,
            "fork child is next in FIFO ready queue");
    exit_status_to_use = status;
    handoff(exit_current);
    proc_scheduler_reap_exited();
    require(selected->state == ZOMBIE && selected->kstack == NULL &&
            selected->aspace == NULL && selected->trapframe == NULL,
            "scheduler reclaims child execution resources off-stack");
    require(proc_schedule_dispatch(&selected) == 0 && selected == parent,
            "parent resumes after child exit");
}

int main(void)
{
    page_init(0);
    proc_init();
    host_set_context_switch_hook(&switch_probe);

    struct proc *parent = prepare_parent();
    handoff(start_scheduler);
    require(proc_current() == parent && parent->state == RUNNING,
            "parent starts RUNNING");

    size_t ready_before = 0;
    struct proc *selected = NULL;
    require(proc_ready_count(&ready_before) == 0 && ready_before == 0,
            "ready queue initially empty");

    parent->fds[0] = (struct file *)(uintptr_t)1;
    require(proc_fork() == -ENOTSUP,
            "fork refuses to silently omit C-owned file references");
    parent->fds[0] = NULL;
    parent->cwd = (struct inode *)(uintptr_t)1;
    require(proc_fork() == -ENOTSUP && proc_wait(0) == -ECHILD,
            "unsupported cwd must not create a child");
    parent->cwd = NULL;

    void *held[NPROC + 2];
    size_t count = 0;
    while (count < NPROC + 2 && (held[count] = page_alloc()) != NULL)
        count++;
    require(page_free_count() == 0 && proc_fork() == -ENOMEM,
            "kernel stack allocation failure");
    while (count) page_free(held[--count]);
    uint64_t available = page_free_count();
    host_set_as_clone_failure(true);
    require(proc_fork() == -ENOMEM,
            "clone allocation failure is returned");
    host_set_as_clone_failure(false);
    require(page_free_count() == available, "clone failure released stack");
    unsigned destroyed = host_test_aspace_destroy_count();
    host_fail_next_clone_binding();
    require(proc_fork() == -EINVAL && page_free_count() == available &&
            host_test_aspace_destroy_count() == destroyed + 1,
            "binding failure releases clone and stack exactly once");
    struct proc *reserved[NPROC - 1];
    for (int i = 0; i < NPROC - 1; ++i)
        require(!proc_reserve_slot(&reserved[i]), "reserve remaining slots");
    require(proc_fork() == -EAGAIN, "full PCB table");
    for (int i = 0; i < NPROC - 1; ++i)
        proc_release_slot(reserved[i]);
    pid_t last = 0;
    for (int i = 0; i < 2 * NPROC; ++i) {
        pid_t id = proc_fork();
        require(id > last, "fresh PID after slot reuse");
        exit_selected_child(parent, id, i);
        require(proc_wait(0) == id && page_free_count() == available,
                "repeated fork/exit/wait releases stack");
        last = id;
    }
    require(proc_ready_count(&ready_before) == 0 && ready_before == 0,
            "failed fork publishes no child");

    pid_t child_pid = proc_fork();
    require(child_pid > 0 && child_pid != parent->pid,
            "successful fork returns a distinct positive PID");
    struct proc *child = proc_lookup_pid(child_pid);
    require(child != NULL && child->state == RUNNABLE &&
            child->parent == parent,
            "fork establishes parent and publishes child");
    require(child->aspace != NULL && child->aspace != parent->aspace &&
            child->trapframe != NULL &&
            child->trapframe != parent->trapframe,
            "fork gives child independent address space and trapframe");
    require(child->kstack != NULL && child->kstack != parent->kstack &&
            (proc_kstack_top(child) & 15U) == 0,
            "fork gives child an independent aligned kernel stack");
    require(child->trapframe->epc == parent->trapframe->epc &&
            child->trapframe->ra == parent->trapframe->ra &&
            child->trapframe->sp == parent->trapframe->sp &&
            child->trapframe->a1 == parent->trapframe->a1,
            "fork copies user registers and EPC");
    require(child->trapframe->a0 == 0,
            "child fork return value is zero");
    require(child->trapframe->kernel_satp == 0 &&
            child->trapframe->kernel_sp == 0 &&
            child->trapframe->kernel_trap == 0 &&
            child->trapframe->kernel_hartid == 0,
            "fork does not inherit trusted kernel trapframe fields");
    require(child->context.ra == proc_first_run_entry_address() &&
            (child->context.sp & 15U) == 0,
            "fork prepares first-run trampoline and aligned stack");
    require(child->cwd == NULL && child->fds[0] == NULL &&
            child->name[0] == 'p' && child->name[5] == 't',
            "fork copies name but does not fabricate C-owned resource inheritance");

    exit_selected_child(parent, child_pid, 0x12345678);
    child->fds[0] = (struct file *)(uintptr_t)1;
    require(proc_wait(0) == -ENOTSUP,
            "wait refuses to discard C-owned child references");
    child->fds[0] = NULL;
    require(proc_wait(UINT64_C(0xdeadbeef)) == -EFAULT,
            "invalid status pointer is rejected");
    require(proc_lookup_pid(child_pid) == child && child->state == ZOMBIE,
            "copyout failure preserves the zombie for retry");
    require(proc_wait(UINT64_C(0x1000)) == child_pid,
            "wait returns the reaped child PID");
    require(host_get_user_status() == 0x12345678,
            "wait copies the complete exit status to user memory");
    require(proc_lookup_pid(child_pid) == NULL,
            "successful wait releases the PCB slot");
    require(proc_wait(0) == -ECHILD,
            "wait with no remaining children returns ECHILD");

    /*
     * A zombie retained by C-owned resources must not make wait() fail while
     * a sibling is still live and can later exit normally.
     */
    pid_t resource_child_pid = proc_fork();
    require(resource_child_pid > 0, "create child retained by C resources");
    exit_selected_child(parent, resource_child_pid, 31);
    struct proc *resource_child = proc_lookup_pid(resource_child_pid);
    require(resource_child != NULL && resource_child->state == ZOMBIE,
            "resource child is a fully reaped zombie");
    resource_child->fds[0] = (struct file *)(uintptr_t)1;

    pid_t live_sibling_pid = proc_fork();
    require(live_sibling_pid > 0, "create live sibling beside blocked zombie");
    handoff(wait_until_child_exits);
    require(parent->state == SLEEPING && proc_current() == NULL,
            "wait sleeps instead of failing while another child is live");

    require(proc_schedule_dispatch(&selected) == 0 &&
            selected != NULL && selected->pid == live_sibling_pid &&
            selected->state == RUNNING,
            "scheduler runs live sibling while resource zombie is retained");
    exit_status_to_use = 32;
    handoff(exit_current);
    proc_scheduler_reap_exited();
    require(parent->state == RUNNABLE,
            "live sibling exit wakes parent waiting beside resource zombie");
    require(proc_schedule_dispatch(&selected) == 0 && selected == parent,
            "parent resumes after live sibling exits");
    require(proc_wait(0) == live_sibling_pid,
            "wait reaps the live sibling despite earlier blocked zombie");
    require(proc_lookup_pid(resource_child_pid) == resource_child &&
            resource_child->state == ZOMBIE,
            "C-owned resource zombie remains retained");
    require(proc_wait(0) == -ENOTSUP,
            "wait reports ENOTSUP when only resource-blocked zombies remain");
    resource_child->fds[0] = NULL;
    require(proc_wait(0) == resource_child_pid && proc_wait(0) == -ECHILD,
            "wait reaps retained zombie after its C resource is released");

    /* Parent calls Wait before child exits: verify sleep and exit wakeup. */
    pid_t blocking_child_pid = proc_fork();
    require(blocking_child_pid > 0, "create child for blocking wait");
    handoff(wait_until_child_exits);
    child = proc_lookup_pid(blocking_child_pid);
    require(child != NULL && child->state == RUNNABLE &&
            parent->state == SLEEPING && proc_current() == NULL,
            "wait blocks parent while its child is still alive");

    require(proc_schedule_dispatch(&selected) == 0 &&
            selected == child && child->state == RUNNING,
            "scheduler runs child while parent sleeps");
    exit_status_to_use = -77;
    handoff(exit_current);
    proc_scheduler_reap_exited();
    require(parent->state == RUNNABLE,
            "child exit wakes its sleeping parent");
    require(proc_schedule_dispatch(&selected) == 0 && selected == parent,
            "scheduler resumes the waiting parent");
    require(proc_wait(0) == blocking_child_pid,
            "resumed parent reaps the exited child");
    require(proc_wait(0) == -ECHILD,
            "blocking wait leaves no duplicate zombie");

    pid_t first = proc_fork(), second = proc_fork();
    require(first > 0 && second > first, "two live children");
    handoff(wait_until_child_exits);
    for (int i = 0; i < 2; ++i) {
        require(proc_schedule_dispatch(&selected) == 0 &&
                selected->pid == (i ? second : first), "FIFO siblings");
        handoff(exit_current);
        proc_scheduler_reap_exited();
    }
    require(proc_schedule_dispatch(&selected) == 0 && selected == parent,
            "parent resumes after sibling exits");
    require(proc_wait(0) == first && proc_wait(0) == second &&
            proc_wait(0) == -ECHILD, "one wait per sibling");
    pid_t stale = proc_fork();
    exit_selected_child(parent, stale, 4);
    /* Parent exit orphans a child; the child is auto-reaped after its exit. */
    pid_t orphan_pid = proc_fork();
    require(orphan_pid > 0, "create child to test orphan cleanup");
    exit_status_to_use = 9;
    handoff(exit_current);
    proc_scheduler_reap_exited();
    require(proc_lookup_pid(stale) == NULL, "already dead orphan reclaimed");
    require(parent->state == ZOMBIE && proc_lookup_pid(orphan_pid) != NULL,
            "parent exit retains runnable child as an orphan");
    require(proc_schedule_dispatch(&selected) == 0 &&
            selected != NULL && selected->pid == orphan_pid,
            "orphan child remains runnable");
    exit_status_to_use = 10;
    handoff(exit_current);
    proc_scheduler_reap_exited();
    require(proc_lookup_pid(orphan_pid) == NULL,
            "orphan child PCB is reclaimed after its execution resources");

    require(proc_ready_validate() == 0,
            "fork/wait/orphan lifecycle preserves scheduler invariants");
    puts("PROC_FORK_WAIT_HOST_SELFTEST: PASS");
    puts("NOTE: host A2 aspace/copyout and context-switch doubles; RV64 user-mode integration remains an A/B acceptance item");
    return 0;
}
