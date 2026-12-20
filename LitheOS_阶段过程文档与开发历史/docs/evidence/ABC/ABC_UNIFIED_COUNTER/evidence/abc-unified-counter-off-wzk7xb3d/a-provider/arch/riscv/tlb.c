#include <kernel/arch.h>

void arch_tlb_flush(void)
{
    __asm__ volatile("sfence.vma zero, zero" : : : "memory");
}
