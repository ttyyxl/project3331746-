#ifndef LITHEOS_ARCH_H
#define LITHEOS_ARCH_H

#include <stdint.h>

struct proc;
struct trapframe;
_Noreturn void arch_enter_user(struct trapframe *, uint64_t, uint64_t, uint64_t);
_Noreturn void arch_user_return(struct proc *);
_Noreturn void arch_user_trap_handler(uint64_t, uint64_t, uint64_t, uint64_t);
struct context;
void arch_context_switch(struct context *old, const struct context *next);

#define ARCH_SSTATUS_SIE (1UL << 1)

/* Save prior SIE and disable local supervisor interrupts. */
uint64_t arch_irq_save(void);

/* Restore only SIE; flags must come from arch_irq_save(). */
void arch_irq_restore(uint64_t flags);

void arch_kernel_irq_entry(void);
void arch_kernel_irq_dispatch(uint64_t cause, uint64_t epc,
                              uint64_t tval, uint64_t status);
void arch_kernel_vector_restore(void);
uint64_t arch_time_read(void);
void arch_set_timer(uint64_t deadline);
void arch_timer_init(uint64_t interval_ticks);
void arch_timer_rearm(void);
void arch_timer_stop(void);
void arch_trap_init(void);
void arch_tlb_flush(void);

#endif
