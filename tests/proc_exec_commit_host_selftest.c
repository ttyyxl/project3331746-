#include <stdio.h>
#include <stdint.h>

#include <kernel/arch.h>
#include <kernel/proc.h>
#include <kernel/mm.h>
#include <uapi/errno.h>

#include "../kernel/proc_internal.h"

struct aspace *host_test_aspace_create(void);
unsigned host_test_aspace_destroy_count(void);

static void unused_entry(struct proc *p) { (void)p; }

static void require(int ok, const char *message)
{
    if (!ok) {
        fprintf(stderr, "FAIL: %s\n", message);
        __builtin_trap();
    }
}

int main(void)
{
    struct proc *current = NULL;
    struct proc *other = NULL;
    struct proc *selected = NULL;
    struct aspace *old_as;
    struct aspace *next_as;
    struct aspace *owned_elsewhere;
    struct aspace *old_out = (struct aspace *)(uintptr_t)1;
    void *saved_kstack;
    pid_t saved_pid;
    struct proc *saved_parent;
    struct file *saved_fd;
    struct inode *saved_cwd;

    page_init(0);
    proc_init();
    require(proc_reserve_slot(&current) == 0 && current != NULL,
            "reserve current process");
    require(proc_reserve_slot(&other) == 0 && other != NULL,
            "reserve unrelated process");

    old_as = host_test_aspace_create();
    next_as = host_test_aspace_create();
    owned_elsewhere = host_test_aspace_create();
    require(proc_bind_aspace(current, old_as) == 0, "bind old image");
    require(proc_bind_aspace(other, owned_elsewhere) == 0,
            "bind unrelated image");
    require(proc_prepare_first_run(current, unused_entry) == 0,
            "prepare current process");
    require(proc_publish_runnable(current) == 0, "publish current process");

    current->parent = other;
    current->cwd = (struct inode *)(uintptr_t)0x1110;
    current->fds[0] = (struct file *)(uintptr_t)0x2220;
    saved_pid = current->pid;
    saved_parent = current->parent;
    saved_kstack = current->kstack;
    saved_fd = current->fds[0];
    saved_cwd = current->cwd;

    require(proc_exec_commit(next_as, NULL) == -EINVAL,
            "reject null old_out");
    require(proc_exec_commit(NULL, &old_out) == -EINVAL && old_out == NULL,
            "reject null next and clear old_out");
    (void)arch_irq_save();
    require(proc_schedule_dispatch(&selected) == 0 && selected == current,
            "dispatch current process to RUNNING");
    require(proc_current() == current && current->state == RUNNING,
            "current process is RUNNING before commit");

    old_out = (struct aspace *)(uintptr_t)1;
    require(proc_exec_commit(owned_elsewhere, &old_out) == -EBUSY &&
            old_out == NULL,
            "reject address space already owned by another process");
    old_out = NULL;
    require(proc_exec_commit(old_as, &old_out) == -EINVAL && old_out == NULL,
            "reject committing the current address space to itself");
    require(proc_exec_commit(next_as, &old_out) == 0 && old_out == old_as,
            "atomically replace current address-space pair");
    require(proc_current() == current && current->state == RUNNING &&
            current->aspace == next_as &&
            current->trapframe == as_trapframe(next_as),
            "new address-space/trapframe pair is installed");
    require(current->pid == saved_pid && current->parent == saved_parent &&
            current->kstack == saved_kstack && current->fds[0] == saved_fd &&
            current->cwd == saved_cwd,
            "exec preserves process identity, kernel stack and resources");
    require(host_test_aspace_destroy_count() == 0,
            "commit transfers old address space without destroying it");

    as_destroy(old_out);
    require(host_test_aspace_destroy_count() == 1,
            "caller can destroy detached old address space exactly once");

    struct aspace *second_next = host_test_aspace_create();
    old_out = NULL;
    require(proc_exec_commit(second_next, &old_out) == 0 &&
            old_out == next_as && current->aspace == second_next &&
            current->trapframe == as_trapframe(second_next),
            "a second exec can replace the pair again");
    as_destroy(old_out);
    require(host_test_aspace_destroy_count() == 2,
            "second detached address space is caller-reclaimed");

    puts("PROC_EXEC_COMMIT_HOST_SELFTEST: PASS");
    return 0;
}
