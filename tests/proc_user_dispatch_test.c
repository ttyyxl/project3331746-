#include <stdint.h>
#include <kernel/arch.h>
#include <kernel/mm.h>
#include <kernel/proc.h>
#include <kernel/panic.h>
#include <kernel/uart.h>
#include <uapi/errno.h>
#include <uapi/syscall.h>

static struct trapframe frame;

static void check_call(uint64_t number, uint64_t expected)
{
    uint64_t *words = (uint64_t *)&frame;
    uint64_t before[sizeof(frame) / sizeof(uint64_t)];
    for (unsigned i = 0; i < sizeof(frame) / sizeof(uint64_t); ++i)
        words[i] = 0x9000UL + i;
    frame.epc = 0x1000;
    frame.a7 = number;
    for (unsigned i = 0; i < sizeof(frame) / sizeof(uint64_t); ++i)
        before[i] = words[i];

    arch_proc_user_dispatch(&frame, 8, 0x1000, 0, 0);
    if (frame.epc != 0x1004 || frame.a0 != expected)
        panic("user dispatch epc/result mismatch");
    for (unsigned i = 0; i < sizeof(frame) / sizeof(uint64_t); ++i) {
        if (i == offsetof(struct trapframe, epc) / 8 ||
            i == offsetof(struct trapframe, a0) / 8)
            continue;
        if (words[i] != before[i])
            panic("user dispatch changed unrelated register");
    }
}

void kernel_main(uint64_t hart, uint64_t dtb)
{
    if (hart != 0 || arch_irq_save() != 0)
        panic("user dispatch test boot state");
    arch_trap_init();
    page_init(dtb);
    proc_init();
    proc_tick(false);
    proc_tick(false);
    check_call(UINT64_MAX, (uint64_t)(int64_t)-ENOSYS);
    check_call(SYS_GETPID, (uint64_t)(int64_t)-EAGAIN);
    check_call(SYS_UPTIME, 2);
    uart_puts("User ecall C dispatch with real B: 3 cases OK\n");
    for (;;)
        __asm__ volatile("wfi");
}
