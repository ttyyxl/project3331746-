/*
 * Host protocol test for B's C-owned cwd/FD references.
 * The file/inode reference routines below are test doubles; this validates
 * B's ownership protocol, not the real disk implementation or RV64 switching.
 */
#include <setjmp.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include <kernel/arch.h>
#include <kernel/fs.h>
#include <kernel/mm.h>
#include <kernel/proc.h>
#include <uapi/errno.h>

#include "../kernel/proc_internal.h"

void host_fs_reset(void);
struct inode *host_fs_root(void);
struct file *host_fs_prepare_shared_file(unsigned descriptor_refs);
struct aspace *host_test_aspace_create(void);
void host_set_context_switch_hook(
    void (*hook)(struct context *old, const struct context *next));
void host_set_as_clone_failure(bool fail);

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

static struct proc *prepare_parent(void)
{
    struct proc *p = NULL;
    require(proc_reserve_slot(&p) == 0 && p != NULL, "reserve parent");
    require(proc_init_cwd(p) == 0, "attach owned root cwd reference");
    require(p->cwd == host_fs_root(), "parent cwd is the filesystem root");
    struct aspace *as = host_test_aspace_create();
    require(proc_bind_aspace(p, as) == 0, "bind parent address space");
    struct trapframe *tf = as_trapframe(as);
    require(tf != NULL, "parent trapframe exists");
    tf->epc = UINT64_C(0x80001234);
    p->name[0] = 'f';
    p->name[1] = 's';
    require(proc_prepare_first_run(p, &dummy_entry) == 0,
            "prepare parent first-run context");
    require(proc_publish_runnable(p) == 0, "publish parent");
    return p;
}

static void exit_selected_child(struct proc *parent, pid_t child_pid,
                                int32_t status)
{
    struct proc *old = NULL;
    struct proc *selected = NULL;
    require(proc_schedule_relinquish(&old) == 0 && old == parent,
            "parent yields to child");
    require(proc_schedule_dispatch(&selected) == 0 && selected != NULL &&
            selected != parent && selected->pid == child_pid,
            "child is selected from FIFO queue");
    exit_status_to_use = status;
    handoff(exit_current);
    proc_scheduler_reap_exited();
    require(selected->state == ZOMBIE && selected->kstack == NULL &&
            selected->aspace == NULL && selected->trapframe == NULL &&
            selected->cwd == NULL,
            "child execution and C resources reaped off-stack");
    for (size_t fd = 0; fd < NOFILE; fd++)
        require(selected->fds[fd] == NULL, "child FD slot cleared on exit");
    require(proc_schedule_dispatch(&selected) == 0 && selected == parent,
            "parent resumes after child exit");
}

int main(void)
{
    host_fs_reset();
    page_init(0);
    proc_init();
    host_set_context_switch_hook(&switch_probe);

    struct proc *cwd_probe = NULL;
    require(proc_reserve_slot(&cwd_probe) == 0 && cwd_probe != NULL,
            "reserve cwd overflow probe");
    struct inode *root = host_fs_root();
    root->ref = INT32_MAX;
    require(proc_init_cwd(cwd_probe) == -EOVERFLOW && cwd_probe->cwd == NULL,
            "root cwd ref overflow is rejected without ownership leak");
    root->ref = 1;
    proc_release_slot(cwd_probe);

    /* INIT construction rollback must drop every FD and cwd reference. */
    struct proc *init_rollback = NULL;
    require(proc_reserve_slot(&init_rollback) == 0 && init_rollback != NULL,
            "reserve INIT rollback probe");
    require(proc_init_cwd(init_rollback) == 0,
            "attach INIT rollback cwd reference");
    struct file *rollback_file = host_fs_prepare_shared_file(2);
    init_rollback->fds[3] = rollback_file;
    init_rollback->fds[4] = rollback_file;
    require(root->ref == 3 && rollback_file->ref == 2,
            "INIT rollback probe owns cwd and two references to one file");
    proc_drop_c_resources(init_rollback);
    require(init_rollback->cwd == NULL && init_rollback->fds[3] == NULL &&
            init_rollback->fds[4] == NULL,
            "INIT rollback clears cwd and every FD before slot release");
    require(root->ref == 1 && rollback_file->ref == 0 &&
            rollback_file->ip == NULL,
            "INIT rollback releases duplicate FD refs and final inode ref");
    proc_release_slot(init_rollback);

    struct proc *parent = prepare_parent();
    require(root->ref == 2, "root ref includes parent cwd ownership");

    struct file *shared = host_fs_prepare_shared_file(2);
    parent->fds[3] = shared;
    parent->fds[4] = shared; /* dup-like descriptors share one file object */
    require(root->ref == 3 && shared->ref == 2,
            "file object owns one inode ref and two descriptor refs");

    handoff(start_scheduler);
    require(proc_current() == parent && parent->state == RUNNING,
            "parent starts RUNNING");

    host_set_as_clone_failure(true);
    require(proc_fork() == -ENOMEM && root->ref == 3 && shared->ref == 2,
            "address-space clone failure leaves parent refs unchanged");
    host_set_as_clone_failure(false);

    shared->ref = INT32_MAX;
    require(proc_fork() == -EOVERFLOW && root->ref == 3,
            "FD ref overflow is rejected before acquiring any child refs");
    shared->ref = 2;

    pid_t child_pid = proc_fork();
    require(child_pid > 0, "fork succeeds with cwd and open descriptors");
    struct proc *child = proc_lookup_pid(child_pid);
    require(child != NULL && child->cwd == parent->cwd &&
            child->fds[3] == shared && child->fds[4] == shared,
            "child inherits cwd and the same shared file objects");
    require(root->ref == 4 && shared->ref == 4,
            "fork increments cwd and each descriptor reference");
    require(shared->offset == 17, "fork preserves shared file offset");

    exit_selected_child(parent, child_pid, 31);
    require(root->ref == 3 && shared->ref == 2,
            "child exit drops only the child's references");
    require(parent->cwd == root && parent->fds[3] == shared &&
            parent->fds[4] == shared,
            "parent references remain valid after child exit");
    require(proc_wait(0) == child_pid, "parent reaps child after resource release");
    require(proc_lookup_pid(child_pid) == NULL, "wait releases child PCB");

    pid_t orphan_pid = proc_fork();
    require(orphan_pid > 0, "fork second child for orphan cleanup");
    struct proc *orphan = proc_lookup_pid(orphan_pid);
    require(orphan != NULL && root->ref == 4 && shared->ref == 4,
            "second child owns its inherited references");

    /* Parent exits first: the child becomes an orphan and keeps its own refs. */
    exit_status_to_use = 41;
    handoff(exit_current);
    proc_scheduler_reap_exited();
    require(parent->state == ZOMBIE && parent->cwd == NULL,
            "parent resources detached after leaving its kernel stack");
    require(root->ref == 3 && shared->ref == 2,
            "parent exit does not release orphan's references");

    struct proc *selected = NULL;
    require(proc_schedule_dispatch(&selected) == 0 && selected == orphan,
            "orphan child remains runnable");
    exit_status_to_use = 42;
    handoff(exit_current);
    proc_scheduler_reap_exited();
    require(proc_lookup_pid(orphan_pid) == NULL,
            "orphan PCB is reclaimed after its own refs are released");
    require(root->ref == 1 && shared->ref == 0 && shared->ip == NULL,
            "final file and cwd puts leave only permanent root reference");
    require(proc_ready_validate() == 0,
            "scheduler invariants survive cwd/FD lifecycle");

    puts("PROC_FS_LIFECYCLE_HOST_SELFTEST: PASS");
    puts("NOTE: host FS/refcount and context-switch doubles; RV64/QEMU acceptance remains required");
    return 0;
}
