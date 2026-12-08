#ifndef LITHEOS_ARCH_H
#define LITHEOS_ARCH_H

#include <stdint.h>

#define ARCH_SSTATUS_SIE (1UL << 1)

/* Save prior SIE and disable local supervisor interrupts. */
uint64_t arch_irq_save(void);

/* Restore only SIE; flags must come from arch_irq_save(). */
void arch_irq_restore(uint64_t flags);

/* Boot-time fatal kernel trap diagnostics; leaves IRQs disabled. */
void arch_trap_init(void);

/* Local hart, all addresses and ASIDs. */
void arch_tlb_flush(void);


struct trapframe;

/*
 * Requires an active kernel page table with the shared trampoline alias.
 * tf is a kernel-accessible pointer; stack top must be 16-byte aligned.
 * Leaves user interrupts disabled in this milestone.
 */
_Noreturn void arch_enter_user(struct trapframe *tf,
                              uint64_t user_satp,
                              uint64_t kernel_stack_top,
                              uint64_t hart_id);

/* Absolute deadline in platform timebase ticks. */
uint64_t arch_time_read(void);
void arch_set_timer(uint64_t deadline);

#endif
