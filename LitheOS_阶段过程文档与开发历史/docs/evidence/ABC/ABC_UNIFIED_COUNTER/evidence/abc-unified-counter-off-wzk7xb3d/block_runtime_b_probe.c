/* Test only: pinned B scheduler/mutex; no production B source modifications. */
#include <kernel/arch.h>
#include <kernel/block.h>
#include <kernel/mm.h>
#include <kernel/panic.h>
#include <kernel/proc.h>
#include <kernel/sync.h>
#include <kernel/trace.h>
#include <kernel/uart.h>
#include <uapi/errno.h>
#include "proc_internal.h"

void kernel_paging_selftest(void);
static struct mutex io_mutex;
static struct proc *workers[2];
static unsigned done, locks, unlocks, slept_observed, irq_events, in_irq;
static uint64_t monitor_baseline;
static uint8_t source[2][512], result[2][512];
static int allow_io(void)
{
    if (in_irq) return 0;
    struct proc *p = proc_current();
    if (!p || proc_pid(p) <= 0 || io_mutex.locked == proc_pid(p)) return 0;
    spin_assert_schedulable();
    return 1;
}
static int acquire(void)
{
    mutex_lock(&io_mutex);
    ++locks;
    return 0;
}
static void release(void)
{
    ++unlocks;
    mutex_unlock(&io_mutex);
}
_Noreturn void arch_kernel_fault(uint64_t, uint64_t, uint64_t, uint64_t);
void arch_kernel_irq_dispatch(uint64_t cause, uint64_t epc,
                              uint64_t tval, uint64_t status)
{
    if (cause != ((1UL << 63) | 5) || !(status & (1UL << 8)))
        arch_kernel_fault(cause, epc, tval, status);
    in_irq = 1;
    arch_timer_rearm();
    proc_tick(false);
    if (storage_fence() != -EPERM) panic("B runtime IRQ call accepted");
    ++irq_events;
    in_irq = 0;
}
/* Force a real scheduling boundary AFTER publishing the DMA request.
 * The next worker enters B mutex_lock and must sleep without touching DMA.
 * This hook exists only in this probe; production polling never yields here. */
void block_runtime_poll_hook(void)
{
    uint64_t satp;
    __asm__ volatile("csrr %0, satp" : "=r"(satp));
    if ((satp >> 60) != 8) panic("runtime probe requires Sv39");
    struct proc *owner = proc_current();
    uint64_t irq = arch_irq_save();
    if (irq != ARCH_SSTATUS_SIE || io_mutex.locked != proc_pid(owner))
        panic("B runtime lost IRQ state or mutex owner");
    if (block_read(2, result[0]) != -EPERM)
        panic("B runtime recursive request accepted");
    proc_yield();
    if (proc_current() != owner || io_mutex.locked != proc_pid(owner))
        panic("B runtime owner changed across yield");
    for (unsigned i = 0; i < 2; ++i)
        if (workers[i] != owner && workers[i]->state == SLEEPING)
            ++slept_observed;
    arch_irq_restore(irq);
    unsigned before = irq_events;
    uint64_t start = arch_time_read();
    while (irq_events == before)
        if (arch_time_read() - start > 10000000UL)
            panic("B runtime IRQ progress stalled");
}
static _Noreturn void worker(struct proc *p)
{
    unsigned id = p == workers[0] ? 0 : 1;
    if (p != workers[id]) panic("unknown runtime worker");
    arch_irq_restore(ARCH_SSTATUS_SIE);
    for (unsigned iteration = 0; iteration < 4; ++iteration) {
        for (unsigned i = 0; i < 512; ++i)
            source[id][i] = (uint8_t)(id * 67 + iteration * 29 + i * 7 + 11);
        int rc = block_write_ctx(2 + id, source[id], TRACE_PHASE_DIRECT_HOME, 0);
#if defined(TEST_BLOCK_TIMEOUT) || defined(TEST_BLOCK_BAD_ID)
#ifdef TEST_BLOCK_TIMEOUT
        if (rc != -ETIMEDOUT && rc != -EIO) panic("B timeout status");
#else
        if (rc != -EIO) panic("B bad ID status");
#endif
        if (block_read(2 + id, result[id]) != -EIO || storage_fence() != -EIO)
            panic("B runtime failure not closed");
        break;
#else
        if (rc || block_read(2 + id, result[id]) || storage_fence())
            panic("B runtime read/write/fence");
        for (unsigned i = 0; i < 512; ++i)
            if (result[id][i] != source[id][i]) panic("B runtime readback");
        proc_yield();
#endif
    }
    if (arch_irq_save() != ARCH_SSTATUS_SIE)
        panic("B runtime caller IRQ state changed");
    ++done;
    proc_exit(0);
}
static _Noreturn void monitor(struct proc *p)
{
    (void)p;
    while (done != 2) {
        if (proc_sleep_ticks(1)) panic("B runtime monitor sleep");
    }
    if (workers[0]->kstack || workers[1]->kstack || workers[0]->aspace ||
        workers[1]->aspace || page_free_count() != monitor_baseline ||
        io_mutex.locked || locks != unlocks || !slept_observed || !irq_events)
        panic("B runtime reclaim/lock/sleep invariant");
#if defined(TEST_BLOCK_TIMEOUT) || defined(TEST_BLOCK_BAD_ID)
    if (trace_write_count() != 0 || block_init() != -EIO)
        panic("B runtime fault cursor/service");
#else
    if (block_successful_write_count() != 8 || trace_write_count() != 0) panic("B runtime write count");
#endif
    if (trace_write_count() != 0)
        panic("block counter differs from validated trace writes");
    uint64_t before = block_successful_write_count();
    if (block_write_ctx(2, source[0], (enum trace_write_phase)99, 0) != -EINVAL ||
        block_successful_write_count() != before)
        panic("invalid request changed block counter");
    trace_end();
    if (block_successful_write_count() != before)
        panic("trace end changed driver counter");
    arch_timer_stop();
    uart_puts("BLOCK_RUNTIME_B_SV39: PASS (real B mutex sleep/wakeup, two workers, IRQs, reclaim)\n");
    for (;;) __asm__ volatile("wfi");
}
static struct proc *create(proc_first_entry_fn entry)
{
    struct proc *p = 0;
    struct aspace *as = 0;
    if (proc_reserve_slot(&p) || as_create(&as) || proc_bind_aspace(p, as) ||
        proc_prepare_first_run(p, entry) || proc_publish_runnable(p))
        panic("B runtime process construction");
    return p;
}
void kernel_main(uint64_t hart, uint64_t dtb)
{
    if (hart) panic("unexpected hart");
    arch_trap_init();
    page_init(dtb);
    kernel_paging_selftest();
    trace_begin("b-runtime", "boot-1", TRACE_GIT_COMMIT, 1);
    if (block_init()) panic("B runtime device init");
    proc_init();
    mutex_init(&io_mutex, "A block runtime");
    struct block_runtime_ops ops = {allow_io, acquire, release};
    if (block_runtime_enable(&ops)) panic("B runtime adapter install");
    (void)create(monitor);
    monitor_baseline = page_free_count();
    workers[0] = create(worker);
    workers[1] = create(worker);
    arch_timer_init(10000);
    proc_scheduler_start();
}
