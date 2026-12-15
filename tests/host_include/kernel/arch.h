#ifndef LITHEOS_TEST_HOST_ARCH_H
#define LITHEOS_TEST_HOST_ARCH_H

#include <stdint.h>

/* Host-only model of the S-mode interrupt-enable bit.  This is not A's CSR
 * implementation and must never be included in an RV64 target build. */
#define ARCH_SSTATUS_SIE (UINT64_C(1) << 1)

uint64_t arch_irq_save(void);
void arch_irq_restore(uint64_t flags);

/* Test-only handoff hook; the host test does not emulate CPU register/stack switching. */
struct context;
void arch_context_switch(struct context *old, const struct context *next);

#endif
