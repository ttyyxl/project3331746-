#include <stdint.h>
#include <kernel/arch.h>
#include <kernel/mm.h>
#include <kernel/proc.h>
#include <kernel/panic.h>
#include <kernel/uart.h>

extern int context_switch_probe(struct context *, const struct context *,
                                uint64_t seed);
#ifdef TEST_CONTEXT_PAGING
void kernel_paging_selftest(void);
#endif

static struct context main_context, worker_context;
static uintptr_t stack_base;
static volatile unsigned progress;

static void check(int ok, const char *message)
{
    if (!ok)
        panic(message);
}

static void worker(void)
{
    uintptr_t sp;
    __asm__ volatile("mv %0, sp" : "=r"(sp));
    check(sp >= stack_base && sp < stack_base + PAGE_SIZE &&
          (sp & 15) == 0, "worker stack range/alignment");

    for (unsigned i = 1; i <= 32; ++i) {
        volatile uint64_t local = 0x12340000UL + i;
        progress = i;
        check(context_switch_probe(&worker_context, &main_context,
                                   0x2000 + i * 32) == 0,
              "worker s0-s11/SP preservation");
        check(local == 0x12340000UL + i, "worker stack local lost");
        check(progress == i, "worker resume order");
    }
    progress = 33;
    arch_context_switch(&worker_context, &main_context);
    panic("completed worker resumed");
}

void kernel_main(uint64_t hart, uint64_t dtb)
{
    check(hart == 0, "context test requires hart zero");
    uint64_t sources;
    __asm__ volatile("csrr %0, sie" : "=r"(sources));
    check(arch_irq_save() == 0 && sources == 0,
          "context test requires disabled interrupts");
    arch_trap_init();
    page_init(dtb);
#ifdef TEST_CONTEXT_PAGING
    kernel_paging_selftest();
#endif
    uint64_t baseline = page_free_count();
    void *stack = page_alloc();
    check(stack != 0, "worker stack allocation");
    stack_base = (uintptr_t)stack;
    worker_context.ra = (uintptr_t)worker;
    worker_context.sp = stack_base + PAGE_SIZE;

    for (unsigned i = 1; i <= 33; ++i) {
        volatile uint64_t local = 0x56780000UL + i;
        check(context_switch_probe(&main_context, &worker_context,
                                   0x8000 + i * 32) == 0,
              "main s0-s11/SP preservation");
        check(progress == i, "main resume order");
        check(local == 0x56780000UL + i, "main stack local lost");
        check(worker_context.sp >= stack_base &&
              worker_context.sp < stack_base + PAGE_SIZE &&
              (worker_context.sp & 15) == 0, "saved worker SP");
    }

    /* Worker is suspended permanently; no further access to its context. */
    page_free(stack);
    check(page_free_count() == baseline, "worker stack resource leak");
    check(arch_irq_save() == 0, "context switch enabled interrupts");
    uart_puts("Context s0-s11 and SP preservation: OK\n");
    uart_puts("Kernel context switch: 33 roundtrips and stack recovery OK\n");
    for (;;)
        __asm__ volatile("wfi");
}
