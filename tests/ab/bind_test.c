#include <stdint.h>
#include <kernel/mm.h>
#include <kernel/proc.h>
#include <kernel/panic.h>
#include <kernel/uart.h>
#include <uapi/errno.h>
#include "kernel/proc_internal.h"

static void require(int ok, const char *message)
{
    if (!ok)
        panic(message);
}

void kernel_main(uint64_t hart, uint64_t dtb)
{
    require(hart == 0, "single hart required");
    page_init(dtb);
    proc_init();

    uint64_t before = page_free_count();
    struct proc *p = NULL;
    struct proc *other = NULL;
    require(proc_reserve_slot(&p) == 0, "first reservation failed");
    require(proc_reserve_slot(&other) == 0, "second reservation failed");
    require(proc_kstack_top(p) != 0 &&
            (proc_kstack_top(p) & 15) == 0,
            "kernel stack top invalid");

    struct aspace *as = NULL;
    struct aspace *spare = NULL;
    require(as_create(&as) == 0, "first aspace failed");
    require(as_create(&spare) == 0, "spare aspace failed");
    require(as_map_zero(as, 0x1000, PAGE_SIZE,
                        U_READ | U_WRITE) == 0,
            "owned user mapping failed");

    struct trapframe *tf = as_trapframe(as);
    require(tf != NULL, "A trapframe accessor failed");
    tf->a0 = 123;

    uint64_t allocated = page_free_count();
    require(proc_bind_aspace(NULL, as) == -EINVAL,
            "null process accepted");
    require(proc_bind_aspace(p, NULL) == -EINVAL,
            "null aspace accepted");
    require(page_free_count() == allocated,
            "invalid binding changed page count");

    require(proc_bind_aspace(p, as) == 0, "binding failed");
    require(proc_aspace(p) == as && proc_trapframe(p) == tf &&
            proc_trapframe(p)->a0 == 123,
            "bound accessors do not match");
    require(page_free_count() == allocated,
            "binding unexpectedly allocated or freed pages");

    require(proc_bind_aspace(other, as) == -EBUSY,
            "duplicate ownership accepted");
    require(proc_aspace(other) == NULL &&
            proc_trapframe(other) == NULL,
            "duplicate ownership modified other process");

    require(proc_bind_aspace(p, spare) == -EBUSY,
            "occupied process accepted another aspace");
    require(as_trapframe(spare) != NULL,
            "failed binding destroyed caller resource");

    /* Failed binding leaves spare owned by this test. */
    as_destroy(spare);

    require(proc_unbind_aspace(p) == 0, "unbind failed");
    /* Do not access as or tf after unbind: B has destroyed them. */
    require(proc_aspace(p) == NULL && proc_trapframe(p) == NULL,
            "unbind did not clear accessor pair");

    uint64_t unbound = page_free_count();
    require(unbound == before - 2,
            "unbind did not reclaim address-space resources");
    require(proc_unbind_aspace(p) == 0 &&
            page_free_count() == unbound,
            "repeated unbind changed resources");

    proc_release_slot(other);
    proc_release_slot(p);
    require(page_free_count() == before,
            "binding lifecycle leaked pages");

    /* A released slot must be reusable with a new owned address space. */
    require(proc_reserve_slot(&p) == 0, "slot reuse failed");
    require(as_create(&as) == 0, "reused aspace failed");
    require(proc_bind_aspace(p, as) == 0, "reused binding failed");
    require(proc_unbind_aspace(p) == 0, "reused unbind failed");
    proc_release_slot(p);
    require(page_free_count() == before,
            "reused lifecycle leaked pages");

    uart_puts("A2/B real aspace binding selftest: OK\n");
    for (;;)
        __asm__ volatile("wfi");
}
