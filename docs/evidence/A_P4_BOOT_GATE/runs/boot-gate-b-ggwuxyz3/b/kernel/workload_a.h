#ifndef LITHEOS_B_WORKLOAD_A_H
#define LITHEOS_B_WORKLOAD_A_H
#include <kernel/boot_config.h>

/* B-private bridge, no change to workload.h. Called before device I/O.
 * 0: continue normal boot. 1: configuration installed, NOT permission to
 * spawn INIT. Negative: stop. Caller owns trace_begin/end and storage gate.
 * When A already read fw_cfg, use b_accept_boot instead of reading twice. */
int b_accept_boot(const struct boot_config *config, void (*finish)(int));
int b_read_boot(struct boot_config *config, void (*finish)(int));
#endif
