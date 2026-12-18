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
int block_init(void);
void block_get_caps(struct block_caps *out);

/* Synchronous, exactly one 512-byte block per operation. */
int block_read(blkno_t bno, void *dst512);
int block_write(blkno_t bno, const void *src512);
/* C supplies immutable per-call attribution; same synchronous transfer path.
 * No global context, task lookup or lifetime beyond return. Does not bypass
 * storage policy or provide runtime serialization. Legacy write uses NONE/0.
 * Invalid phase returns -EINVAL before submission. With trace off, valid
 * context has no output effect. Existing startup-only driver limits remain. */
int block_write_ctx(blkno_t bno, const void *src512,
                    enum trace_write_phase phase, uint64_t txn_id);


/* Unsupported real flush returns -ENOTSUP. */
int block_flush(void);

/* Profile-dependent boundary; not automatically a real hardware flush. */
int storage_fence(void);

#endif
