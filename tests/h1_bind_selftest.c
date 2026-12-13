#include <kernel/mm.h>
#include <kernel/proc.h>
#include <kernel/panic.h>
#include <kernel/uart.h>
#include <uapi/errno.h>
#include "../kernel/proc_internal.h"

static void check(int ok, const char *message)
{
    if (!ok)
        panic(message);
}

void kernel_main(uint64_t hart, uint64_t dtb)
{
    check(hart == 0, "H1 requires hart zero");
    page_init(dtb);
    proc_init();
    uint64_t baseline = page_free_count();
    check(as_trapframe(NULL) == NULL, "NULL trapframe accessor");

    for (unsigned iteration = 0; iteration < 16; ++iteration) {
        struct proc *p = NULL, *other = NULL;
        struct aspace *as = NULL, *spare = NULL;
        check(proc_reserve_slot(&p) == 0, "reserve first process");
        check(proc_reserve_slot(&other) == 0, "reserve second process");
        check(proc_kstack_top(p) != 0 &&
              proc_kstack_top(p) % 16 == 0, "kernel stack accessor");
        check(as_create(&as) == 0 && as_create(&spare) == 0,
              "create real address spaces");
        check(as_map_zero(as, 0x1000, PAGE_SIZE,
                          U_READ | U_WRITE) == 0, "map owned user page");
        struct trapframe *tf = as_trapframe(as);
        check(tf != NULL, "real trapframe");
        tf->epc = 0x1000;
        tf->a0 = iteration;

        check(proc_bind_aspace(NULL, as) == -EINVAL, "null process");
        check(proc_bind_aspace(p, NULL) == -EINVAL, "null aspace");
        check(proc_bind_aspace(p, as) == 0, "bind real aspace");
        check(proc_aspace(p) == as && proc_trapframe(p) == tf &&
              proc_trapframe(p)->a0 == iteration, "matching borrowed pair");
        check(proc_bind_aspace(p, as) == -EBUSY, "duplicate bind");
        check(proc_bind_aspace(other, as) == -EBUSY, "duplicate owner");
        check(proc_aspace(other) == NULL &&
              proc_trapframe(other) == NULL, "failed owner unchanged");

        check(proc_bind_aspace(p, spare) == -EBUSY, "reject replacement");
        /* Failed binding leaves spare owned by this caller. */
        as_destroy(spare);
        check(proc_unbind_aspace(p) == 0, "unbind destroys real aspace");
        check(proc_aspace(p) == NULL && proc_trapframe(p) == NULL,
              "unbind clears pair");
        check(proc_unbind_aspace(p) == 0, "repeated unbind");
        proc_release_slot(other);
        proc_release_slot(p);
        check(page_free_count() == baseline, "H1 binding resource leak");
    }
    uart_puts("H1 real A/B binding and rollback: 16 cycles PASS\n");
    for (;;)
        __asm__ volatile("wfi");
}
