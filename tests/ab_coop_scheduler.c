#include <stdint.h>
#include <kernel/arch.h>
#include <kernel/mm.h>
#include <kernel/proc.h>
#include <kernel/panic.h>
#include <kernel/uart.h>
#include "proc_internal.h"

#ifdef TEST_AB_COOP_PAGING
void kernel_paging_selftest(void);
#endif

static struct proc *tasks[3];
static volatile unsigned turn;
static unsigned progress[3];
static uint64_t stable_pages;

static void check(int ok, const char *message)
{
    if (!ok)
        panic(message);
}

static void task_entry(struct proc *p)
{
    unsigned id;
    for (id = 0; id < 3 && tasks[id] != p; ++id) {}
    check(id < 3, "unknown scheduled process");
    uintptr_t top = proc_kstack_top(p);
    for (unsigned round = 0; round < 16; ++round) {
        uintptr_t sp;
        __asm__ volatile("mv %0, sp" : "=r"(sp));
        check(top != 0 && sp >= top - PAGE_SIZE && sp < top &&
              (sp & 15) == 0, "scheduled stack range/alignment");
        check(proc_current() == p, "incorrect current process");
        spin_assert_schedulable();
        check(turn == round * 3 + id, "FIFO execution order");
        check(proc_ready_validate() == 0, "ready queue invariant");
        size_t ready = 0;
        check(proc_ready_count(&ready) == 0 && ready == 2,
              "ready queue count");
        volatile uint64_t local = 0x12340000UL + round * 16 + id;
        ++progress[id];
        ++turn;
        proc_yield();
        check(proc_current() == p, "yield resumed wrong process");
        check(local == 0x12340000UL + round * 16 + id,
              "yield lost stack local");
        spin_assert_schedulable();
    }
    check(turn == 48 && progress[0] == 16 &&
          progress[1] == 16 && progress[2] == 16,
          "not all processes progressed");
    check(page_free_count() == stable_pages,
          "scheduler allocated or lost pages");
    uart_puts("A3/B cooperative scheduler: 3 processes, 48 turns OK\n");
    /* No exit/reaping implementation yet. Retain live process resources. */
    for (;;)
        __asm__ volatile("wfi");
}

void kernel_main(uint64_t hart, uint64_t dtb)
{
    check(hart == 0 && arch_irq_save() == 0, "scheduler boot state");
    uint64_t sources;
    __asm__ volatile("csrr %0, sie" : "=r"(sources));
    check(sources == 0, "scheduler test requires sie zero");
    arch_trap_init();
    page_init(dtb);
#ifdef TEST_AB_COOP_PAGING
    kernel_paging_selftest();
#endif

    proc_init();
    for (unsigned i = 0; i < 3; ++i) {
        struct aspace *as = 0;
        check(proc_reserve_slot(&tasks[i]) == 0, "reserve process");
        check(as_create(&as) == 0, "create real address space");
        check(proc_bind_aspace(tasks[i], as) == 0, "bind real aspace");
        check(proc_trapframe(tasks[i]) == as_trapframe(as),
              "real trapframe pairing");
        check(proc_prepare_first_run(tasks[i], task_entry) == 0,
              "prepare first entry");
        check(proc_publish_runnable(tasks[i]) == 0, "publish process");
    }
    stable_pages = page_free_count();
    proc_scheduler_start();
}
