#include <stdint.h>
#include <kernel/plic.h>
#include <kernel/panic.h>

#define BASE 0x0c000000UL
#define ENABLE (BASE + 0x2080UL)
#define THRESHOLD (BASE + 0x201000UL)
#define CLAIM (BASE + 0x201004UL)

static uint32_t read_reg(uintptr_t address)
{
    __asm__ volatile("fence iorw, iorw" : : : "memory");
    uint32_t value = *(volatile uint32_t *)address;
    __asm__ volatile("fence iorw, iorw" : : : "memory");
    return value;
}

static void write_reg(uintptr_t address, uint32_t value)
{
    __asm__ volatile("fence iorw, iorw" : : : "memory");
    *(volatile uint32_t *)address = value;
    __asm__ volatile("fence iorw, iorw" : : : "memory");
}

void plic_block_init(unsigned irq)
{
    if (irq < 1 || irq > 8)
        panic("invalid QEMU block IRQ");
    /* This startup driver owns context 1; no other IRQ users yet. */
    write_reg(ENABLE, 0);
    write_reg(ENABLE + 4, 0);
    write_reg(BASE + irq * 4, 1);
    write_reg(THRESHOLD, 0);
    write_reg(ENABLE, 1U << irq);
    if (read_reg(ENABLE) != (1U << irq) ||
        read_reg(ENABLE + 4) != 0 ||
        read_reg(THRESHOLD) != 0 ||
        read_reg(BASE + irq * 4) != 1)
        panic("PLIC configuration mismatch");
}

uint32_t plic_claim(void)
{
    return read_reg(CLAIM);
}

void plic_complete(uint32_t irq)
{
    if (irq == 0 || irq > 53)
        panic("invalid PLIC completion");
    write_reg(CLAIM, irq);
}

void plic_block_disable(void)
{
    write_reg(ENABLE, 0);
    write_reg(ENABLE + 4, 0);
}
