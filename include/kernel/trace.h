#ifndef LITHEOS_TRACE_H
#define LITHEOS_TRACE_H
#include <stdint.h>

/*
 * Startup-only, single hart. IDs: 1..63 ASCII letters/digits/_/-/.
 * Call begin before any block I/O. All calls require SIE off.
 * No held device/fs/file locks, reentry, scheduling or concurrent writers.
 * Payload pointers are borrowed only during the call.
 * phase=NONE and txn_id=0 until C supplies transaction context.
 */
void trace_begin(const char *run_id, const char *boot_id,
                 const char *git_commit, uint32_t disk_version);
/* Read required host IDs through fixed QEMU fw_cfg MMIO.
 * Requires SIE=0, sie=0 and mapped MMIO when paging is active.
 * Files contain exactly 1..63 identifier bytes, without NUL/newline.
 * Invalid/missing config panics before trace_begin; never silently defaults.
 */
void trace_begin_host(const char *git_commit, uint32_t disk_version);

void trace_write_ok(uint64_t block, const uint8_t *snapshot);
void trace_write_error(uint64_t block, int error);
void trace_model_fence(void);
void trace_end(void);
#endif
