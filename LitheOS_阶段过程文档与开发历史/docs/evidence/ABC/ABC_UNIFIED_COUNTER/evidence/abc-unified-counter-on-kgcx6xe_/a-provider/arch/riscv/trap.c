#include <stdint.h>
#include <kernel/arch.h>
#include <kernel/panic.h>
#include <kernel/uart.h>

extern void arch_kernel_fault_entry(void);
static void print_hex(uint64_t value)
{
    static const char digits[] = "0123456789abcdef";
    uart_puts("0x");
    for (int shift = 60; shift >= 0; shift -= 4)
        uart_putc(digits[(value >> shift) & 15]);
}

static void print_register(const char *name, uint64_t value)
{
    uart_puts(name);
    print_hex(value);
    uart_puts("\n");
}

#ifdef H2_KERNEL_IRQ
/* Restore only stvec on a trusted kernel stack, preserving STIE. */
void arch_kernel_vector_restore(void)
{
    uint64_t status;
    __asm__ volatile("csrr %0, sstatus" : "=r"(status) : : "memory");
    if (status & ARCH_SSTATUS_SIE)
        panic("vector restore with SIE enabled");
    __asm__ volatile("csrw stvec, %0" : : "r"((uintptr_t)arch_kernel_irq_entry) : "memory");
}
#endif

void arch_trap_init(void)
{
    (void)arch_irq_save();
    __asm__ volatile("csrw sie, zero" : : : "memory");
#ifdef H2_KERNEL_IRQ
    arch_kernel_vector_restore();
#else
    __asm__ volatile("csrw stvec, %0" : : "r"((uintptr_t)arch_kernel_fault_entry) : "memory");
#endif
}

_Noreturn void arch_kernel_fault(uint64_t cause, uint64_t epc,
                                uint64_t tval, uint64_t status)
{
    uart_puts("\nKERNEL TRAP\n");
    print_register("scause:  ", cause);
    print_register("sepc:    ", epc);
    print_register("stval:   ", tval);
    print_register("sstatus: ", status);
    panic("fatal kernel trap");
}
