#ifndef LITHEOS_BOOT_GATE_H
#define LITHEOS_BOOT_GATE_H
#include <kernel/boot_config.h>
/* All callbacks synchronous; config storage must outlive consumers.
 * begin: establish BOOT identity before any disk access; never writes disk.
 * configure: distribute configuration to B and C, without disk I/O.
 * storage: initialize device, apply journal policy and mount/recover once.
 *          0 means successful usable state; positive results are errors.
 * start_init: publish INIT only after all prior steps succeed.
 * finish: end recovery-only session or report failure; must not start INIT.
 * No callbacks run under a lock acquired by this module. Caller ensures boot
 * context, IRQ/mapping prerequisites, no concurrent/reentrant boot execution.
 * This is an orchestration API, not a C recovery implementation. */
struct boot_gate_ops {
    int (*begin)(const struct boot_config *);
    int (*configure)(const struct boot_config *);
    int (*storage)(const struct boot_config *);
    int (*start_init)(void);
    void (*finish)(int);
};
/* Fresh zero-initialized state, permanent one-shot, including failed attempts.
 * No success result alone authorizes another INIT publication. */
struct boot_gate { unsigned attempted; };
int boot_gate_run(struct boot_gate *, const struct boot_config *,
                  const struct boot_gate_ops *);
#endif
