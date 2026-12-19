/* B-owned single-hart adapter. The IRQ wrapper is required at link time. */
#include <kernel/arch.h>
#include <kernel/block.h>
#include <kernel/proc.h>
#include <kernel/sync.h>
#include <uapi/errno.h>
#include <stdint.h>
#include "sync_internal.h"

static struct mutex device_mutex;
static unsigned irq_active;
static int installed;

static int allowed(void)
{
    if (!installed || irq_active || !spin_context_is_clear()) return 0;
    struct proc *p = proc_current();
    return p && p->state == RUNNING &&
           p->pid > 0 && device_mutex.locked != p->pid;
}

static int acquire(void)
{
    mutex_lock(&device_mutex);
    return 0;
}

static void release(void)
{
    mutex_unlock(&device_mutex);
}

int b_block_runtime_install(void)
{
    static const struct block_runtime_ops ops = {allowed, acquire, release};
    if (installed) return -EBUSY;
    mutex_init(&device_mutex, "block runtime");
    int rc = block_runtime_enable(&ops);
    if (!rc) installed = 1;
    return rc;
}

/* Link with --wrap=arch_kernel_irq_dispatch. No disk operation is legal
 * while the kernel interrupt handler runs, even with a current process. */
extern void __real_arch_kernel_irq_dispatch(uint64_t, uint64_t, uint64_t, uint64_t);
void __wrap_arch_kernel_irq_dispatch(uint64_t cause, uint64_t epc,
                                      uint64_t tval, uint64_t status)
{
    ++irq_active;
    __real_arch_kernel_irq_dispatch(cause, epc, tval, status);
    --irq_active;
}
