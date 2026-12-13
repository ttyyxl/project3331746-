/* Shared resource tests: host stubs OR real A allocator/IRQ on RV64. */
#include <kernel/mm.h>
#include <kernel/panic.h>
#include <kernel/proc.h>
#include <kernel/uart.h>
#include <uapi/errno.h>
#include "../kernel/proc_internal.h"

#ifndef B_KSTACK_CASE
#define B_KSTACK_CASE 0
#endif

static struct procinfo_v1 snapshot[NPROC];
static struct proc *slots[NPROC];

static void check(bool ok, const char *msg)
{
    if (!ok)
        panic(msg);
}

static void check_resources(void)
{
    uint64_t baseline = page_free_count();
    check(proc_kstack_top(NULL) == 0, "NULL stack");
    check(proc_kstack_top((struct proc *)(uintptr_t)1) == 0,
          "foreign pointer stack");
    struct proc fake;
    check(proc_kstack_top(&fake) == 0, "foreign object stack");
    proc_init();
    check(proc_kstack_top((struct proc *)(uintptr_t)1) == 0,
          "initialized foreign pointer");
    check(proc_reserve_slot(NULL) == -EINVAL, "NULL reserve output");

    for (size_t i = 0; i < NPROC; i++) {
        check(proc_reserve_slot(&slots[i]) == 0, "reserve");
        struct proc *p = slots[i];
        uint64_t base = (uint64_t)(uintptr_t)p->kstack;
        check(base != 0 && base % PAGE_SIZE == 0, "stack base alignment");
        check(proc_kstack_top(p) == base + PAGE_SIZE &&
              proc_kstack_top(p) % 16 == 0, "stack top range/alignment");
        volatile unsigned char *bytes = p->kstack;
        for (size_t j = 0; j < PAGE_SIZE; j++)
            check(bytes[j] == 0, "stack initial zero");
        bytes[0] = 0x12;
        bytes[PAGE_SIZE - 1] = 0x34;
        check(proc_aspace(p) == NULL && proc_trapframe(p) == NULL,
              "borrowed accessors initially NULL");
        for (size_t j = 0; j < i; j++)
            check(p->pid != slots[j]->pid && p->kstack != slots[j]->kstack,
                  "unique PID/page");
    }
    check(page_free_count() == baseline - NPROC, "one page per reservation");
    struct proc *extra = slots[0];
    check(proc_reserve_slot(&extra) == -EAGAIN && extra == NULL,
          "full table output");
    check(proc_snapshot(snapshot, NPROC) == NPROC, "snapshot count");
    pid_t last_pid = proc_pid(slots[NPROC - 1]);
    for (size_t i = 0; i < NPROC; i++) {
        proc_release_slot(slots[i]);
        check(proc_kstack_top(slots[i]) == 0 && slots[i]->kstack == NULL &&
              slots[i]->state == UNUSED, "released slot");
    }
    check(page_free_count() == baseline, "release no leak");
    check(proc_reserve_slot(&extra) == 0 && extra == slots[0] &&
          proc_pid(extra) > last_pid, "reuse/PID monotonic");
    last_pid = proc_pid(extra);
    void *saved_stack = extra->kstack;
    extra->kstack = NULL;
    check(proc_kstack_top(extra) == 0, "empty stack no fake top");
    extra->kstack = (void *)(uintptr_t)(UINT64_MAX - 15);
    check(proc_kstack_top(extra) == 0, "forged stack rejected");
    extra->kstack = saved_stack;
    check(proc_kstack_top(extra) != 0, "ownership restored");
    proc_release_slot(extra);

    /* Exhaust the real allocator (or stub pool) without large stack arrays. */
    void *held = NULL;
    void *page;
    while ((page = page_alloc()) != NULL) {
        *(void **)page = held;
        held = page;
    }
    check(page_free_count() == 0, "exhaustion");
    extra = slots[0];
    check(proc_reserve_slot(&extra) == -ENOMEM && extra == NULL,
          "allocation failure output");
    check(proc_snapshot(snapshot, NPROC) == 0 &&
          slots[0]->state == UNUSED && proc_kstack_top(slots[0]) == 0,
          "failure rolled back EMBRYO");
    check(page_free_count() == 0, "failure leaked no page");
    while (held != NULL) {
        void *next = *(void **)held;
        page_free(held);
        held = next;
    }
    check(page_free_count() == baseline, "exhaustion recovery");
    check(proc_reserve_slot(&extra) == 0 && extra == slots[0] &&
          proc_pid(extra) == last_pid + 2, "failed PID consumed; slot reusable");
    proc_release_slot(extra);
    check(page_free_count() == baseline, "final no leak");

    uart_puts("B_KSTACK resource/alignment/OOM/reuse: PASS\n");
}

static void run_tests(void)
{
    check_resources();
#if B_KSTACK_CASE == 1
    proc_release_slot((struct proc *)(uintptr_t)1);
#elif B_KSTACK_CASE == 2
    struct proc *p;
    check(proc_reserve_slot(&p) == 0, "panic case reserve");
    proc_release_slot(p);
    proc_release_slot(p);
#elif B_KSTACK_CASE == 3
    struct proc *p;
    check(proc_reserve_slot(&p) == 0, "resource case reserve");
    p->aspace = (struct aspace *)(uintptr_t)1;
    proc_release_slot(p);
#elif B_KSTACK_CASE != 0
#error Unsupported B_KSTACK_CASE
#endif
    uart_puts("B_KSTACK_SELFTEST: PASS\n");
}

#ifdef B_KSTACK_HOST
int main(void)
{
    uart_puts("HOST STUB allocator/IRQ/locks; real B proc\n");
    page_init(0);
    run_tests();
    return 0;
}
#else
void kernel_main(uint64_t hart, uint64_t dtb)
{
    check(hart == 0, "single hart only");
    page_init(dtb);
    run_tests();
    for (;;)
        __asm__ volatile("wfi"); /* Test halt, never a fake scheduler. */
}
#endif
