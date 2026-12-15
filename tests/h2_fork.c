#include <kernel/arch.h>
#include <kernel/mm.h>
#include <kernel/proc.h>
#include <kernel/uart.h>
#include <kernel/panic.h>
#include "../kernel/proc_internal.h"
#include "../mm/aspace_internal.h"

extern char fork_start[], fork_end[];
void kernel_paging_selftest(void);
static struct proc *parent;
static struct proc *child;
static uint64_t baseline;
static pid_t saved_pid;

/* Called after the real S-mode timer tick, never inject a tick here. */
void h2_idle_observe(void)
{
    if (proc_current()) return;
    if (parent->state == SLEEPING && !child) {
        saved_pid = (pid_t)parent->trapframe->s2;
        child = proc_lookup_pid(saved_pid);
        if (!child || child == parent || child->parent != parent ||
            child->state != SLEEPING || child->trapframe == parent->trapframe ||
            child->kstack == parent->kstack || !child->kstack ||
            as_satp(child->aspace) == as_satp(parent->aspace))
            panic("fork: invalid sleeping pair");
        uint64_t a, b, flags;
        if (pt_lookup(parent->aspace->root, 0x7000, &a, &flags) ||
            pt_lookup(child->aspace->root, 0x7000, &b, &flags) || a == b ||
            *(volatile uint64_t *)(uintptr_t)(a + 0xfe0) != 123 ||
            *(volatile uint64_t *)(uintptr_t)(b + 0xfe0) != 456)
            panic("fork: stack copy or isolation");
        uart_puts("H2: fork dual return and isolated stacks OK\n");
    }
    if (parent->state != ZOMBIE) return;
    arch_timer_stop();
    if (!child || parent->exit_status != 77 || proc_lookup_pid(saved_pid) ||
        child->state != UNUSED || parent->kstack || parent->aspace ||
        parent->trapframe || page_free_count() != baseline)
        panic("fork: lifecycle or reclamation");
    uart_puts("H2: blocked wait, EFAULT retry and ECHILD OK\n");
#ifdef H2_CHILD_FAULT
    uart_puts("H2: child illegal instruction status 258 OK\n");
#else
    uart_puts("H2: child PID and exit status OK\n");
#endif
    uart_puts("H2: fork page recovery PASS\n");
}

void kernel_main(uint64_t hart, uint64_t dtb)
{
    if (hart || arch_irq_save()) panic("fork boot");
    arch_trap_init();
    page_init(dtb);
    kernel_paging_selftest();
    proc_init();
    baseline = page_free_count();
    struct aspace *as = NULL;
    uint64_t pa, flags;
    size_t len = (uintptr_t)fork_end - (uintptr_t)fork_start;
    if (proc_reserve_slot(&parent) || as_create(&as) || !len || len > PAGE_SIZE ||
        as_map_zero(as, 0x1000, PAGE_SIZE, U_READ | U_EXEC) ||
        as_map_zero(as, 0x7000, PAGE_SIZE, U_READ | U_WRITE) ||
        pt_lookup(as->root, 0x1000, &pa, &flags)) panic("fork setup");
    for (size_t j = 0; j < len; ++j)
        ((uint8_t *)(uintptr_t)pa)[j] = ((uint8_t *)fork_start)[j];
    if (proc_bind_aspace(parent, as)) panic("fork bind");
    parent->trapframe->epc = 0x1000;
    parent->trapframe->sp = 0x8000;
    if (proc_prepare_first_run(parent, arch_user_return) || proc_publish_runnable(parent))
        panic("fork publish");
    __asm__ volatile("fence.i" ::: "memory");
    arch_timer_init(100000);
    proc_scheduler_start();
}
