#ifndef LITHEOS_KERNEL_PLIC_H
#define LITHEOS_KERNEL_PLIC_H
#include <stdint.h>

/* Fixed QEMU virt: hart 0 supervisor context 1.
 * Caller keeps local interrupts disabled; one block IRQ, IDs 1..8.
 */
void plic_block_init(unsigned irq);
uint32_t plic_claim(void);
void plic_complete(uint32_t irq);
void plic_block_disable(void);
#endif
