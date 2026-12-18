#include <stdint.h>
#include <stddef.h>
#include <kernel/arch.h>
#include <kernel/mm.h>
#include <kernel/proc.h>
#include <kernel/panic.h>
#include <kernel/uart.h>
#include "kernel/proc_internal.h"
#include "mm/pt.h"

extern char user_probe_start[], user_probe_end[];
void kernel_paging_selftest(void);
_Noreturn void arch_user_return(struct proc *p);

static struct proc *test_proc;
static unsigned traps;

static void require(int condition, const char *message)
{
    if (!condition)
        panic(message);
}

_Noreturn void arch_user_trap_handler(uint64_t cause, uint64_t epc,
                                     uint64_t tval, uint64_t status)
{
    (void)tval;
    uint64_t sp;
    __asm__ volatile("mv %0, sp" : "=r"(sp));

    uint64_t top = proc_kstack_top(test_proc);
    require(top != 0 && sp >= top - PAGE_SIZE && sp < top &&
            (sp & 15) == 0,
            "handler not on B-owned kernel stack");

    struct trapframe *tf = proc_trapframe(test_proc);
    require(tf != NULL && cause == 8 && !(status & (1UL << 8)),
            "expected U-mode ecall");
    require(epc == (traps == 0 ? 0x1008UL : 0x1010UL) &&
            tf->epc == epc && tf->a7 == 85 &&
            tf->a1 == 0x1234 && tf->sp == 0x40000000UL,
            "process return context mismatch");

    if (traps == 0) {
        require(tf->a0 == 42, "first return value mismatch");
        ++traps;
        tf->a0 = 100;
        tf->epc += 4;
        uart_puts("B-owned kernel stack handler: OK\n");
        arch_user_return(test_proc);
    }

    require(tf->a0 == 101, "second return value mismatch");
    uart_puts("A/B accessor-based user return: OK\n");
    uart_puts("A/B kernel stack U-mode roundtrip: OK\n");

    /* Currently executing on this stack: do not release it here. */
    for (;;)
        __asm__ volatile("wfi");
}

void kernel_main(uint64_t hart, uint64_t dtb)
{
    require(hart == 0, "single hart required");
    arch_trap_init();
    page_init(dtb);
    kernel_paging_selftest();
    proc_init();

    require(proc_reserve_slot(&test_proc) == 0,
            "process stack reservation failed");

    struct aspace *as = NULL;
    require(as_create(&as) == 0, "aspace creation failed");
    require(as_map_zero(as, 0x1000, PAGE_SIZE,
                        U_READ | U_EXEC) == 0,
            "user code mapping failed");
    require(as_map_zero(as, 0x3fffc000UL, 4 * PAGE_SIZE,
                        U_READ | U_WRITE) == 0,
            "user stack mapping failed");

    /*
     * as_satp exposes the root PPN; this isolated A test inspects it
     * using A's internal page-table helper to initialize RX code.
     */
    pagetable_t root = (pagetable_t)(uintptr_t)(
        (as_satp(as) & ((1UL << 44) - 1)) << 12);
    uint64_t pa, permissions;
    require(pt_lookup(root, 0x1000, &pa, &permissions) == 0,
            "code lookup failed");

    size_t length = (uintptr_t)user_probe_end -
                    (uintptr_t)user_probe_start;
    require(length <= PAGE_SIZE, "user probe too large");
    for (size_t i = 0; i < length; ++i)
        ((uint8_t *)(uintptr_t)pa)[i] =
            ((const uint8_t *)user_probe_start)[i];

    struct trapframe *tf = as_trapframe(as);
    require(tf != NULL, "missing trapframe");
    tf->epc = 0x1000;
    tf->sp = 0x40000000UL;
    tf->a1 = 0x1234;

    require(proc_bind_aspace(test_proc, as) == 0,
            "process binding failed");
    __asm__ volatile("fence.i" : : : "memory");

    uart_puts("TEST: accessor-based process return\n");
    arch_user_return(test_proc);
}
