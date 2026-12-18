#include <stdint.h>
#include <kernel/arch.h>
#include <kernel/mm.h>
#include <kernel/proc.h>
#include <kernel/panic.h>

void kernel_paging_selftest(void);
_Noreturn void user_roundtrip_selftest(void);

void kernel_main(uint64_t hart, uint64_t dtb)
{
    if (hart != 0 || arch_irq_save() != 0)
        panic("real user test boot state");
    arch_trap_init();
    page_init(dtb);
    kernel_paging_selftest();
    proc_init();
    proc_tick(false);
    proc_tick(false);
    user_roundtrip_selftest();
}
