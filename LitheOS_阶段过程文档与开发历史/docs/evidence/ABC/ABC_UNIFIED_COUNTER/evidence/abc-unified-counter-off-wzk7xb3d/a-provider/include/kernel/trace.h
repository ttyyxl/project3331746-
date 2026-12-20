#ifndef LITHEOS_TRACE_H
#define LITHEOS_TRACE_H
#include <stdint.h>

/* Single hart. Each event saves/disables/restores SIE for an entire record.
 * No scheduling, IRQ-handler calls, recursive emission or held device/FS/file
 * spinlocks. Timer/UART IRQ code must not print ordinary UART logs.
 * Caller keeps payload valid during call. phase NONE/txn0 remains until A06.
 * This serializes event output, not the block request lifecycle. */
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
uint64_t trace_write_count(void);
void trace_op_begin(uint64_t op_id, const char *op,
                    const char *path, uint64_t length);
void trace_op_end(uint64_t op_id, int64_t result);
/* C calls observation APIs only at actual protocol boundaries.
 * Errors are negative project errno; output errno is positive magnitude.
 * Boundary write cursors always come from the shared completed-write count.
 * These functions do not implement commit, rollback or replay. */
enum trace_commit_state {
    TRACE_COMMIT_EMPTY, TRACE_COMMIT_VALID, TRACE_COMMIT_INVALID
};
void trace_tx_begin(uint64_t txn_id, uint64_t reserve, uint64_t op_id);
void trace_tx_committed(uint64_t txn_id);
void trace_tx_abort(uint64_t txn_id, int error);
void trace_tx_clean(uint64_t txn_id);
void trace_recovery_begin(enum trace_commit_state state);
void trace_recovery_end(uint64_t replayed_blocks, int result);


/* Explicit per-write context; never inferred from a global current task.
 * C supplies protocol phase and transaction ID. Snapshot is borrowed only
 * during the synchronous call. This API does not submit disk I/O. */
enum trace_write_phase {
    TRACE_PHASE_NONE,
    TRACE_PHASE_LOG_PAYLOAD, TRACE_PHASE_LOG_DESC,
    TRACE_PHASE_LOG_COMMIT, TRACE_PHASE_HOME_INSTALL,
    TRACE_PHASE_LOG_CLEAR, TRACE_PHASE_DIRECT_HOME,
    TRACE_PHASE_RECOVERY_HOME, TRACE_PHASE_RECOVERY_CLEAR
};
void trace_write_ok_ctx(uint64_t block, const uint8_t *snapshot,
                       enum trace_write_phase phase, uint64_t txn_id);
void trace_write_error_ctx(uint64_t block, int error,
                          enum trace_write_phase phase, uint64_t txn_id);

#endif
