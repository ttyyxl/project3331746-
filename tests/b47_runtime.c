/* B integration probe. The only scheduling hook is test-only. */
#include <kernel/arch.h>
#include <kernel/block.h>
#include <kernel/mm.h>
#include <kernel/panic.h>
#include <kernel/proc.h>
#include <kernel/trace.h>
#include <kernel/uart.h>
#include <uapi/errno.h>
#include "../kernel/boot_p4.h"
#include "../kernel/proc_internal.h"
#include "../kernel/sync_internal.h"

void kernel_paging_selftest(void);
static struct proc *workers[2];
static unsigned done, slept, ticks;
static uint64_t baseline;
static uint8_t source[2][512], result[2][512];
extern void __real_arch_timer_rearm(void);
/* Called inside the real kernel IRQ dispatch, with B's IRQ guard active. */
void __wrap_arch_timer_rearm(void)
{
    if (storage_fence() != -EPERM) panic("B47 IRQ accepted");
    ++ticks;
    __real_arch_timer_rearm();
}
void block_runtime_poll_hook(void)
{
    struct proc *owner = proc_current();
    uint64_t flags = arch_irq_save();
    if (block_read(2, result[0]) != -EPERM) panic("B47 recursive I/O");
    /* Syscall entry may have SIE clear. Do not schedule in that case. */
    if (!flags) { arch_irq_restore(flags); return; }
    if (flags != ARCH_SSTATUS_SIE) panic("B47 IRQ state");
    proc_yield();
    if (proc_current() != owner) panic("B47 owner changed");
    for (unsigned i = 0; i < 2; ++i)
        if (workers[i] != owner && workers[i]->state == SLEEPING) ++slept;
    arch_irq_restore(flags);
    unsigned before = ticks;
    uint64_t start = arch_time_read();
    while (ticks == before)
        if (arch_time_read() - start > 10000000UL) panic("B47 timer stalled");
}
static _Noreturn void worker(struct proc *p)
{
    unsigned id = p == workers[0] ? 0 : 1;
    if (p != workers[id]) panic("B47 worker");
    arch_irq_restore(ARCH_SSTATUS_SIE);
    struct spinlock held;
    spin_init(&held, "B47 held");
    spin_lock(&held);
    if (block_read(2, result[id]) != -EPERM) panic("B47 spinlock I/O");
    spin_unlock(&held);
    for (unsigned n = 0; n < 4; ++n) {
        for (unsigned i = 0; i < 512; ++i)
            source[id][i] = (uint8_t)(id * 67 + n * 29 + i * 7 + 11);
        int rc = block_write_ctx(2 + id, source[id], TRACE_PHASE_DIRECT_HOME, 0);
#if defined(TEST_BLOCK_TIMEOUT) || defined(TEST_BLOCK_BAD_ID)
#ifdef TEST_BLOCK_TIMEOUT
        if (rc != -ETIMEDOUT && rc != -EIO) panic("B47 timeout");
#else
        if (rc != -EIO) panic("B47 bad ID");
#endif
        if (block_read(2 + id, result[id]) != -EIO || storage_fence() != -EIO)
            panic("B47 failure not closed");
        break;
#else
        if (rc || block_read(2 + id, result[id]) || storage_fence())
            panic("B47 I/O");
        for (unsigned i = 0; i < 512; ++i)
            if (result[id][i] != source[id][i]) panic("B47 readback");
        proc_yield();
#endif
    }
#if !defined(TEST_BLOCK_TIMEOUT) && !defined(TEST_BLOCK_BAD_ID)
    uint64_t flags = arch_irq_save();
    if (flags != ARCH_SSTATUS_SIE || block_read(2 + id, result[id]) ||
        arch_irq_save() != 0) panic("B47 disabled IRQ read");
    arch_irq_restore(flags);
#endif
    if (arch_irq_save() != ARCH_SSTATUS_SIE) panic("B47 SIE changed");
    ++done;
    proc_exit(0);
}
static _Noreturn void monitor(struct proc *p)
{
    (void)p;
    while (done != 2) if (proc_sleep_ticks(1)) panic("B47 sleep");
    if (workers[0]->kstack || workers[1]->kstack ||
        workers[0]->aspace || workers[1]->aspace ||
        page_free_count() != baseline || !slept || !ticks)
        panic("B47 reclaim or contention");
#if defined(TEST_BLOCK_TIMEOUT) || defined(TEST_BLOCK_BAD_ID)
    if (trace_write_count() || block_init() != -EIO) panic("B47 fault count");
#else
    if (trace_write_count() != 8) panic("B47 write count");
#endif
    trace_end();
    arch_timer_stop();
    uart_puts("B47_RUNTIME: PASS\n");
    for (;;) __asm__ volatile("wfi");
}
static struct proc *create(proc_first_entry_fn entry)
{
    struct proc *p = 0;
    struct aspace *as = 0;
    if (proc_reserve_slot(&p) || as_create(&as) || proc_bind_aspace(p, as) ||
        proc_prepare_first_run(p, entry) || proc_publish_runnable(p))
        panic("B47 construction");
    return p;
}
void kernel_main(uint64_t hart, uint64_t dtb)
{
    if (hart) panic("B47 hart");
    arch_trap_init();
    page_init(dtb);
    kernel_paging_selftest();
    trace_begin("b47-runtime", "boot-1", B_TRACE_REV, 1);
    if (block_init()) panic("B47 device");
    proc_init();
    if (b_block_runtime_install() || b_block_runtime_install() != -EBUSY)
        panic("B47 install");
    if (block_read(2, result[0]) != -EPERM) panic("B47 no process I/O");
    (void)create(monitor);
    baseline = page_free_count();
    workers[0] = create(worker);
    workers[1] = create(worker);
    arch_timer_init(10000);
    proc_scheduler_start();
}
