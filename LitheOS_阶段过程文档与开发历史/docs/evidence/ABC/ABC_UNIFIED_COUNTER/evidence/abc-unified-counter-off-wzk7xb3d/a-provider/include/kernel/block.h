#ifndef LITHEOS_KERNEL_BLOCK_H
#define LITHEOS_KERNEL_BLOCK_H

#include <stdbool.h>
#include <stdint.h>
#include <uapi/abi.h>
#include <kernel/trace.h>

struct block_caps {
    uint32_t sector_bytes;
    uint32_t atomic_model_bytes;
    uint64_t sector_count;
    bool flush_supported;
};

/*
 * Contract declarations: implementation is being extracted from the probe.
 * These declarations alone do not make the API available for linking.
 */
/* Optional single-hart runtime adapter, installed after block_init and before
 * scheduling consumers, with SIE=0 and sie=0. No disable/reconfigure operation.
 * allowed(): nonblocking check that caller is a process in a sleepable context,
 * not an IRQ handler, not recursive, and holds no spinlock. lock(): acquire an
 * exclusive sleeping lock; 0 means held, negative means no ownership acquired.
 * unlock(): release it. All callbacks enter/return with SIE=0. The adapter must
 * keep its lock and callback code alive permanently. A copies this structure.
 * This lock serializes reads, writes, fences and trace emission; it is NOT a
 * device spinlock. The driver never yields with a hardware request unowned.
 * I/O polling preserves caller SIE; IRQ handlers must never call block I/O.
 * Runtime mapping still requires the existing supported DMA address mode.
 */
struct block_runtime_ops {
    int (*allowed)(void);
    int (*lock)(void);
    void (*unlock)(void);
};
int block_runtime_enable(const struct block_runtime_ops *ops);
#ifdef BLOCK_RUNTIME_TEST
void block_runtime_poll_hook(void);
#endif

int block_init(void);
void block_get_caps(struct block_caps *out);

/* Synchronous, exactly one 512-byte block per operation. */
int block_read(blkno_t bno, void *dst512);
int block_write(blkno_t bno, const void *src512);
/* C supplies immutable per-call attribution; same synchronous transfer path.
 * No global context, task lookup or lifetime beyond return. Uses the same
 * request ownership and runtime adapter as reads. Legacy write uses NONE/0.
 * Invalid phase returns -EINVAL before submission. With trace off, valid
 * context has no output effect. Without the runtime adapter, startup-only IRQ limits remain. */
int block_write_ctx(blkno_t bno, const void *src512,
                    enum trace_write_phase phase, uint64_t txn_id);


/* Unsupported real flush returns -ENOTSUP. */
int block_flush(void);
/* Per-boot device lifetime, independent of trace build/session. Snapshot saves
 * and restores IRQ state, never sleeps/allocates/emits. Counts each 512B write
 * after validated successful completion: journal, recovery and direct writes.
 * Reads, fences and failed/uncertain/rejected requests do not count. Zero before
 * first success. No reset API; use start/end deltas for experiments. Not physical
 * media writes. At UINT64_MAX reject further writes with -EOVERFLOW before DMA
 * publication; no wrap. Cross-boot identity requires run_id/boot_id. */
uint64_t block_successful_write_count(void);

/* Profile-dependent boundary; not automatically a real hardware flush. */
int storage_fence(void);

#endif
