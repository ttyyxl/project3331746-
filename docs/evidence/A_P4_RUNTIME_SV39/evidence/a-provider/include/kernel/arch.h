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

/*
 * Install the process-integration kernel trap vector on hart 0.
 * Call before enabling sources; leaves global SIE and all sie bits off.
 * Link proc_kernel_entry.S, proc_trap.c, timer.c and B's proc_tick.
 * Kernel timer callback is accounting-only and must return with SIE off.
 * External IRQs are not supported by this vector yet.
 */
void arch_proc_trap_init(void);

/* Local hart, all addresses and ASIDs. */
void arch_tlb_flush(void);


struct context;

/*
 * Cooperative kernel context switch: save old, restore next.
 * Caller disables interrupts and exclusively owns distinct live contexts.
 * Both stacks remain alive and 16-byte aligned. Same kernel address space,
 * gp and hart tp; no satp, CSR, process state or ownership changes.
 * Saves ra/sp/s0-s11; caller-saved registers follow the C ABI.
 * A fresh context needs a valid ra entry and sp; entry must not return.
 */
void arch_context_switch(struct context *old, const struct context *next);

struct trapframe;
/*
 * User-trap policy bridge, called after saving the complete user frame.
 * Requires SIE off, SPP=U, tf->epc matching observed epc, and no held locks.
 * tf must remain live during syscall_dispatch.
 * On syscall return, caller must reacquire the current process/frame:
 * exec may have replaced them. Do not reuse the old tf after dispatch.
 * Timer callback may schedule only under B's agreed user-trap policy.
 */
void arch_proc_user_dispatch(struct trapframe *tf, uint64_t cause,
                             uint64_t epc, uint64_t tval, uint64_t status);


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

/*
 * Single-hart periodic timer policy. All calls require global SIE off.
 * interval_ticks uses platform timebase units; caller supplies the value.
 * init arms now+interval and enables STIE, without enabling global SIE.
 * rearm must run before the tick callback; it schedules from current time.
 * stop disables STIE and cancels the deadline. Other sie bits are preserved.
 * No process accounting, scheduling, or catch-up ticks are performed here.
 */
void arch_timer_init(uint64_t interval_ticks);
void arch_timer_rearm(void);
void arch_timer_stop(void);

#endif
