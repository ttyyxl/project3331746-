#include <kernel/arch.h>

uint64_t arch_irq_save(void)
{
    uint64_t previous;
    __asm__ volatile(
        "csrrc %0, sstatus, %1"
        : "=r"(previous)
        : "r"(ARCH_SSTATUS_SIE)
        : "memory"
    );
    return previous & ARCH_SSTATUS_SIE;
}

void arch_irq_restore(uint64_t flags)
{
    if (flags & ARCH_SSTATUS_SIE) {
        __asm__ volatile(
            "csrs sstatus, %0"
            :
            : "r"(ARCH_SSTATUS_SIE)
            : "memory"
        );
    } else {
        __asm__ volatile(
            "csrc sstatus, %0"
            :
            : "r"(ARCH_SSTATUS_SIE)
            : "memory"
        );
    }
}
