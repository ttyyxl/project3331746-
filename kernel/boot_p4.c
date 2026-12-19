/* B startup integration for the pinned A boot gate. C owns mount/recovery. */
#include <kernel/block.h>
#include <kernel/boot_config.h>
#include <kernel/boot_gate.h>
#include <kernel/buf.h>
#include <kernel/trace.h>
#include <kernel/uart.h>
#include <uapi/errno.h>
#ifdef B_FS_V1
#include <kernel/fs.h>
#ifdef B_C_LEGACY_MOUNT
#include "fs_mount_b.h"
#endif
#endif
#include "boot_p4.h"
#ifdef B_WORKLOAD
#include "workload_a.h"
#include "workload.h"
#endif

static struct boot_config config;
static struct boot_gate gate;
static int tracing;
static int same(const char *a, const char *b)
{
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}
static void end_trace(int status)
{
    (void)status;
    if (tracing) { tracing = 0; trace_end(); }
}
#ifdef B_WORKLOAD
static void workload_finish(int status)
{
    uart_puts(status ? "B P4 workload failed\n" : "B P4 workload exited successfully\n");
    end_trace(status);
}
#endif
static int begin(const struct boot_config *c)
{
    /* A missing fw_cfg configuration denotes legacy normal boot. */
    trace_begin(c->configured ? c->run_id : "normal",
                c->configured ? c->boot_id : "boot-1", B_TRACE_REV,
#ifdef B_FS_V1
                1
#else
                0
#endif
    );
    tracing = 1;
    return 0;
}
static int configure(const struct boot_config *c)
{
#ifdef B_WORKLOAD
    if (same(c->mode, "normal")) return -EINVAL;
    int rc = b_accept_boot(c, workload_finish);
    return rc == 1 ? 0 : rc;
#else
    return same(c->mode, "normal") ? 0 : -ENOSYS;
#endif
}
static int storage(const struct boot_config *c)
{
    /* No C policy setter or authoritative recovery result is available in
     * this B checkout. Never mount under an unselected experiment policy. */
    if (c->configured || !same(c->mode, "normal")) return -ENOSYS;
#ifndef B_FS_V1
    return -ENOSYS;
#else
    int rc = block_init();
    if (rc) return rc;
    binit();
#ifdef B_C_LEGACY_MOUNT
    return b_fs_mount_legacy();
#else
    return fs_mount();
#endif
#endif
}
static void finish(int rc)
{
    end_trace(rc);
    if (rc) uart_puts("B P4 boot stopped: storage/configuration unavailable\n");
    else uart_puts("B P4 recovery-only finished\n");
}
int b_p4_boot(void)
{
    static const struct boot_gate_ops ops = {
        begin, configure, storage, b_init_publish, finish
    };
    int rc = boot_config_read(&config);
    if (rc) return rc;
    rc = boot_gate_run(&gate, &config, &ops);
    if (rc || same(config.mode, "recovery-only")) return rc ? rc : -ENOSYS;
    rc = b_block_runtime_install();
    if (rc) end_trace(rc);
    return rc;
}
