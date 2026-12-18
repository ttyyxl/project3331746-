#include <kernel/uart_rx.h>
#include <kernel/arch.h>
#include <kernel/proc.h>
#include <kernel/sync.h>
#include <kernel/panic.h>
#include <uapi/errno.h>
#include <limits.h>
#define RX_CAP 256U
#define UART_IRQ 10U
static struct spinlock rx_lock;
static unsigned char data[RX_CAP];
static unsigned head, tail, count;
static uint64_t dropped;
static int ready;
#ifdef UART_RX_VERIFY
static unsigned verify_sleeps, verify_resumes;
int uart_rx_verify_blocked(void)
{
    return verify_sleeps >= 6 && verify_resumes == verify_sleeps;
}
#endif
#ifdef UART_RX_HOST_TEST
extern unsigned char uart_test_read(unsigned);
extern void uart_test_enable(void);
extern uint32_t uart_test_claim(void);
extern void uart_test_complete(uint32_t);
#define hw_read uart_test_read
#define hw_enable uart_test_enable
#define hw_claim uart_test_claim
#define hw_complete uart_test_complete
#else
static unsigned char hw_read(unsigned reg)
{
    unsigned char v = *(volatile unsigned char *)(0x10000000UL + reg);
    __asm__ volatile("fence iorw, iorw" ::: "memory");
    return v;
}
static void hw_enable(void)
{
    volatile unsigned char *uart = (void *)0x10000000UL;
    /* Keep early polling TX untouched. DLAB must be clear before IER access. */
    uart[3] &= (unsigned char)~0x80U;
    uart[1] = 0;
    *(volatile uint32_t *)(0x0c000000UL + 4 * UART_IRQ) = 1;
    *(volatile uint32_t *)0x0c002080UL |= 1U << UART_IRQ;
    *(volatile uint32_t *)0x0c201000UL = 0;
    uart[1] = 1; /* receive-data interrupt only */
    __asm__ volatile("fence iorw, iorw" ::: "memory");
    __asm__ volatile("csrs sie, %0" :: "r"(1UL << 9) : "memory");
}
static uint32_t hw_claim(void)
{
    uint32_t irq = *(volatile uint32_t *)0x0c201004UL;
    __asm__ volatile("fence iorw, iorw" ::: "memory");
    return irq;
}
static void hw_complete(uint32_t irq)
{
    __asm__ volatile("fence iorw, iorw" ::: "memory");
    *(volatile uint32_t *)0x0c201004UL = irq;
    __asm__ volatile("fence iorw, iorw" ::: "memory");
}
#endif
void uart_rx_init(void)
{
    uint64_t flags = arch_irq_save();
    if (ready || flags) panic("uart RX init requires first call with SIE off");
    spin_init(&rx_lock, "uart-rx");
    head = tail = count = 0;
    dropped = 0;
    ready = 1;
    hw_enable();
    arch_irq_restore(flags);
}
void uart_external_irq(void)
{
    if (!ready) panic("UART external IRQ before init");
    uint32_t irq = hw_claim();
    if (irq == 0) return; /* spurious external interrupt */
    if (irq != UART_IRQ) {
        hw_complete(irq);
        panic("unhandled PLIC source");
    }
    spin_lock(&rx_lock);
    while (hw_read(5) & 1U) {
        unsigned char c = hw_read(0);
        if (count == RX_CAP) {
            if (dropped != UINT64_MAX) ++dropped;
        } else {
            data[head] = c;
            head = (head + 1) % RX_CAP;
            ++count;
        }
    }
    if (count) proc_wakeup(&count);
    spin_unlock(&rx_lock);
    hw_complete(irq);
}
int uart_read(void *dst, size_t n)
{
    if (n == 0) return 0;
    if (!dst || n > INT_MAX) return -EINVAL;
    if (!ready) return -EAGAIN;
    uint64_t flags = arch_irq_save();
    if (!proc_current()) {
        arch_irq_restore(flags);
        return -EPERM;
    }
    spin_lock(&rx_lock);
    while (count == 0) {
#ifdef UART_RX_VERIFY
        ++verify_sleeps;
#endif
        proc_sleep(&count, &rx_lock);
#ifdef UART_RX_VERIFY
        ++verify_resumes;
#endif
    }
    size_t copied = 0;
    while (copied < n && count) {
        ((unsigned char *)dst)[copied++] = data[tail];
        tail = (tail + 1) % RX_CAP;
        --count;
    }
    spin_unlock(&rx_lock);
    arch_irq_restore(flags);
    return (int)copied;
}
uint64_t uart_rx_dropped(void)
{
    if (!ready) return 0;
    spin_lock(&rx_lock);
    uint64_t value = dropped;
    spin_unlock(&rx_lock);
    return value;
}
