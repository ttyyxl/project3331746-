#ifndef LITHEOS_ARCH_H
#define LITHEOS_ARCH_H

#include <stdint.h>

struct context;
void arch_context_switch(struct context *old, const struct context *next);

#define ARCH_SSTATUS_SIE (1UL << 1)

/* Save prior SIE and disable local supervisor interrupts. */
uint64_t arch_irq_save(void);

/* Restore only SIE; flags must come from arch_irq_save(). */
void arch_irq_restore(uint64_t flags);

void arch_trap_init(void);
void arch_tlb_flush(void);

#endif
