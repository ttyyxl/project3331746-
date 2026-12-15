#include <kernel/arch.h>
#include <kernel/mm.h>
#include <kernel/proc.h>
#include <kernel/uart.h>
#include <kernel/panic.h>
#include <kernel/syscall.h>
#include "../kernel/proc_internal.h"
#include "../mm/aspace_internal.h"

_Static_assert(SYS_GETPID == 5, "probe syscall ABI");
extern char h2_start[], h2_loop[], h2_end[];
void kernel_paging_selftest(void);
static struct proc *tasks[2];
static uint64_t observed[2], progress[2];
static unsigned visits[2];

void h2_user_observe(struct proc *p, uint64_t epc)
{
    uint64_t n = observed[0] + observed[1];
    unsigned i = (n / PROC_TIME_SLICE_TICKS) & 1;
    if (p != tasks[i] || proc_uptime_ticks() != n ||
        tasks[0]->user_ticks != observed[0] || tasks[1]->user_ticks != observed[1])
        panic("unexpected slice order or duplicate tick");
    struct trapframe *tf = p->trapframe;
    if (epc >= 0x1000 + (uintptr_t)h2_loop - (uintptr_t)h2_start &&
        epc < 0x1000 + (uintptr_t)h2_end - (uintptr_t)h2_start - 4) {
        if (tf->a0 != (uint64_t)proc_pid(p) || tf->s0 != tf->a0 || tf->sp != 0x7ff0)
            panic("user register or stack mismatch");
        if (tf->s2 > progress[i]) {
            progress[i] = tf->s2;
            visits[i] |= 1U << (n / PROC_TIME_SLICE_TICKS);
        }
    }
    ++observed[i];
}

void h2_user_finish(void)
{
    if (proc_uptime_ticks() != 4 * PROC_TIME_SLICE_TICKS + 1)
        return;
    if (tasks[0]->user_ticks != 2 * PROC_TIME_SLICE_TICKS + 1 ||
        tasks[1]->user_ticks != 2 * PROC_TIME_SLICE_TICKS ||
        (visits[0] & 5) != 5 || (visits[1] & 10) != 10)
        panic("missing U progress after switch");
    arch_timer_stop();
    uart_puts("H2: both U tasks getpid and private stacks OK\n");
    uart_puts("H2: four U slices A B A B and resume A OK\n");
    uart_puts("H2: user preemption PASS\n");
    for (;;) __asm__ volatile("wfi");
}

void kernel_main(uint64_t hart, uint64_t dtb)
{
    if (hart || arch_irq_save()) panic("boot state");
    arch_trap_init();
    page_init(dtb);
    kernel_paging_selftest();
    proc_init();
    for (unsigned i = 0; i < 2; ++i) {
        struct aspace *as = NULL;
        uint64_t pa, perm;
        size_t len = (uintptr_t)h2_end - (uintptr_t)h2_start;
        if (proc_reserve_slot(&tasks[i]) || as_create(&as) || !len || len > PAGE_SIZE ||
            as_map_zero(as, 0x1000, PAGE_SIZE, U_READ | U_EXEC) ||
            as_map_zero(as, 0x7000, PAGE_SIZE, U_READ | U_WRITE) ||
            pt_lookup(as->root, 0x1000, &pa, &perm))
            panic("user probe setup");
        for (size_t j = 0; j < len; ++j)
            ((uint8_t *)(uintptr_t)pa)[j] = ((uint8_t *)h2_start)[j];
        struct proc *p = tasks[i];
        if (proc_bind_aspace(p, as)) panic("bind");
        p->trapframe->epc = 0x1000;
        p->trapframe->sp = 0x8000;
        p->trapframe->s0 = (uint64_t)proc_pid(p);
        if (proc_prepare_first_run(p, arch_user_return) || proc_publish_runnable(p))
            panic("publish");
    }
    if (tasks[0]->trapframe == tasks[1]->trapframe || tasks[0]->kstack == tasks[1]->kstack ||
        as_satp(tasks[0]->aspace) == as_satp(tasks[1]->aspace)) panic("shared user context");
    __asm__ volatile("fence.i" ::: "memory");
    arch_timer_init(100000);
    proc_scheduler_start();
}
