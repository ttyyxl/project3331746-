#include "kernel/journal.h"
#include "kernel/buf.h"
#include "kernel/block.h"
#include "kernel/panic.h"
#include "shared/fs_disk.h"
#include "uapi/errno.h"
#include <stdint.h>
#include "kernel/proc.h"
#define J_COMMIT_MAGIC 0x4c434f4du
#define J_DESC_MAGIC   0x4c444553u
#define J_VERSION      1u

struct jentry {
    uint32_t target;      // 目标块号
    uint32_t payload_crc; // 该 payload 块内容的 CRC32
};

static struct {
    int active;
    uint64_t txn_id;
    int count;
    struct jentry entries[FS_LOG_CAPACITY];
} tx;

static uint32_t j_crc32(const uint8_t *data, uint32_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (uint32_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int k = 0; k < 8; k++) {
            if (crc & 1u) crc = (crc >> 1) ^ 0xEDB88320u;
            else          crc >>= 1;
        }
    }
    return ~crc;
}

static uint32_t rd_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint64_t rd_le64(const uint8_t *p) {
    uint64_t v = 0;
    for (int i = 7; i >= 0; i--) v = (v << 8) | (uint64_t)p[i];
    return v;
}
static void wr_le32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static void wr_le64(uint8_t *p, uint64_t v) {
    for (int i = 0; i < 8; i++) p[i] = (uint8_t)(v >> (8 * i));
}
static int all_zero(const uint8_t *p, int from, int to) {
    for (int i = from; i < to; i++) if (p[i]) return 0;
    return 1;
}

#ifdef CONFIG_BLOCK_TRACE
#define EVENT(call) call
#else
#define EVENT(call) ((void)0)
#endif

/* 单活动事务。原子试锁不自旋、不跨 I/O 关中断。启动期没有当前进程。 */
static uintptr_t owner;
static uint64_t last_id;
static int blocked;
static uint8_t image[FS_LOG_CAPACITY][FS_BLOCK_SIZE];
static struct {
    struct buf *slot;
    uint8_t before[FS_BLOCK_SIZE];
    int dirty;
} undo[FS_LOG_CAPACITY];
static const uint8_t zero[FS_BLOCK_SIZE];

static uintptr_t caller(void) {
    uintptr_t p = (uintptr_t)proc_current();
    return p ? p : 1;
}

static int acquire(void) {
    uintptr_t expected = 0;
    return __atomic_compare_exchange_n(&owner, &expected, caller(), 0,
        __ATOMIC_ACQUIRE, __ATOMIC_RELAXED) ? 0 : -EBUSY;
}

static void release(void) {
    for (int i = 0; i < tx.count; i++) undo[i].slot = 0;
    tx.active = 0;
    __atomic_store_n(&owner, 0, __ATOMIC_RELEASE);
}

static void require_owner(void) {
    if (__atomic_load_n(&owner, __ATOMIC_ACQUIRE) != caller() || !tx.active)
        panic("日志事务所有者错误");
}

int journal_active(void) {
    return __atomic_load_n(&owner, __ATOMIC_ACQUIRE) != 0;
}

/* 全部后像保存在静态区，校验和安装使用同一份字节。 */
static int validate(void) {
    uint8_t c[FS_BLOCK_SIZE];
    uint8_t d[FS_BLOCK_SIZE];
    if (block_read(FS_LOG_COMMIT_BLK, c) < 0) return -EIO;
    if (all_zero(c, 0, FS_BLOCK_SIZE)) return 0;
    // commit 记录校验
    if (rd_le32(c + 0) != J_COMMIT_MAGIC) return -ECORRUPT;
    if (rd_le32(c + 4) != J_VERSION) return -ECORRUPT;
    uint64_t txn = rd_le64(c + 8);
    uint32_t count = rd_le32(c + 16);
    uint32_t desc_crc = rd_le32(c + 20);
    uint32_t commit_crc = rd_le32(c + 24);
    if (rd_le32(c + 28) != 0) return -ECORRUPT;          // flags
    if (count < 1 || count > FS_LOG_CAPACITY) return -ECORRUPT;
    if (!all_zero(c, 32, FS_BLOCK_SIZE)) return -ECORRUPT;
    c[24] = c[25] = c[26] = c[27] = 0;                  // commit_crc 字段清零再算
    if (j_crc32(c, FS_BLOCK_SIZE) != commit_crc) return -ECORRUPT;

    // 描述符校验
    if (block_read(FS_LOG_DESC_BLK, d) < 0) return -EIO;
    if (rd_le32(d + 0) != J_DESC_MAGIC) return -ECORRUPT;
    if (rd_le32(d + 4) != J_VERSION) return -ECORRUPT;
    if (rd_le64(d + 8) != txn) return -ECORRUPT;
    uint32_t dcount = rd_le32(d + 16);
    uint32_t stored_crc = rd_le32(d + 20);
    if (rd_le64(d + 24) != 0) return -ECORRUPT;           // reserved
    if (dcount != count) return -ECORRUPT;
    if (!all_zero(d, 32 + (int)count * 8, FS_BLOCK_SIZE)) return -ECORRUPT;
    d[20] = d[21] = d[22] = d[23] = 0;                  // stored_crc 字段清零再算
    if (j_crc32(d, FS_BLOCK_SIZE) != stored_crc) return -ECORRUPT;
    if (desc_crc != stored_crc) return -ECORRUPT;

    // 只校验，不写盘。
    for (uint32_t i = 0; i < count; i++) {
        uint32_t t = rd_le32(d + 32 + (int)i * 8);
        uint32_t pc = rd_le32(d + 32 + (int)i * 8 + 4);
        if (t < FS_INODE_START || t >= FS_TOTAL_BLOCKS) return -ECORRUPT;
        for (uint32_t k = 0; k < i; k++)
            if (tx.entries[k].target == t) return -ECORRUPT;
        if (block_read(FS_LOG_PAYLOAD_BLK + i, image[i]) < 0) return -EIO;
        if (j_crc32(image[i], FS_BLOCK_SIZE) != pc) return -ECORRUPT;
        tx.entries[i].target = t;
    }
    tx.count = (int)count;
    tx.txn_id = txn;
    return 0;
}

static uint64_t commits, aborts, replays, writes_ok;
static int direct_mode;

void journal_set_direct(int enabled) {
    direct_mode = enabled;
}

static int journal_write(uint32_t block, const void *src,
                         enum trace_write_phase phase, uint64_t id) {
    int rc = block_write_ctx(block, src, phase, id);
    if (!rc) ++writes_ok;
    return rc;
}

void journal_counts(uint64_t *c, uint64_t *a, uint64_t *r, uint64_t *w) {
    *c = commits;
    *a = aborts;
    *r = replays;
    *w = writes_ok;
}

static int install(int recovery, int *done) {
    for (int i = 0; i < tx.count; i++) {
        uint32_t target = tx.entries[i].target;
        int rc = journal_write(target, image[i],
            recovery ? TRACE_PHASE_RECOVERY_HOME : TRACE_PHASE_HOME_INSTALL, tx.txn_id);
        if (rc) return rc;
        bcache_invalidate(target);
        ++*done;
    }
    /* 屏障三：确认所有目标已安装，方可清除提交标志。 */
    int rc = storage_fence();
    if (rc) return rc;
    rc = journal_write(FS_LOG_COMMIT_BLK, zero,
        recovery ? TRACE_PHASE_RECOVERY_CLEAR : TRACE_PHASE_LOG_CLEAR, tx.txn_id);
    if (rc) return rc;
    /* 屏障四：清零完成后才允许复用日志区。 */
    return storage_fence();
}

int journal_replay(void) {
    int rc = acquire();
    if (rc) return rc;
    tx.count = 0;
    int done = 0;
    rc = validate();
    EVENT(trace_recovery_begin(rc ? TRACE_COMMIT_INVALID :
        (tx.count ? TRACE_COMMIT_VALID : TRACE_COMMIT_EMPTY)));
    if (!rc && tx.count) {
        rc = install(1, &done);
        if (!rc && last_id < tx.txn_id) last_id = tx.txn_id;
    }
    replays += done;
    EVENT(trace_recovery_end(done, rc));
    blocked = rc != 0;
    release();
    return rc;
}

int journal_begin(uint64_t op_id) {
    int rc = acquire();
    if (rc) return rc;
    if (blocked || last_id == UINT64_MAX) {
        rc = blocked ? -EIO : -EOVERFLOW;
        release();
        return rc;
    }
    tx.active = 1;
    tx.count = 0;
    tx.txn_id = ++last_id;
    (void)op_id;
    EVENT(trace_tx_begin(tx.txn_id, FS_LOG_CAPACITY, op_id ? op_id : tx.txn_id));
    return 0;
}

int journal_accessible(void) {
    uintptr_t held = __atomic_load_n(&owner, __ATOMIC_ACQUIRE);
    return !held || held == caller();
}

int journal_pinned(const struct buf *b) {
    if (journal_active())
        for (int i = 0; i < tx.count; i++)
            if (undo[i].slot == b) return 1;
    return 0;
}

/* 写前固定缓存槽，重复修改同块只保存一次前像。
 * 当前一次写至多 4 数据块、4 位图块和 1 inode 块。 */
void journal_touch(struct buf *b) {
    if (!journal_active()) return;
    require_owner();
    if (journal_pinned(b)) return;
    int i = tx.count;
    if (journal_log(b->bno, b->data)) panic("文件系统预留额度错误");
    undo[i].slot = b;
    undo[i].dirty = b->dirty;
    for (int k = 0; k < FS_BLOCK_SIZE; k++) undo[i].before[k] = b->data[k];
}

int journal_log(uint32_t bno, const uint8_t *data) {
    require_owner();
    if (bno < FS_INODE_START || bno >= FS_TOTAL_BLOCKS) return -EINVAL;
    int i = 0;
    while (i < tx.count && tx.entries[i].target != bno) i++;
    if (i == FS_LOG_CAPACITY) return -ELOGFULL;
    if (i == tx.count) tx.count++;
    tx.entries[i].target = bno;
    for (int j = 0; j < FS_BLOCK_SIZE; j++) image[i][j] = data[j];
    return 0;
}

void journal_abort(int error) {
    require_owner();
    for (int i = 0; i < tx.count; i++) {
        struct buf *b = undo[i].slot;
        if (!b) {
            bcache_invalidate(tx.entries[i].target);
            continue;
        }
        for (int k = 0; k < FS_BLOCK_SIZE; k++) b->data[k] = undo[i].before[k];
        b->dirty = undo[i].dirty;
    }
    ++aborts;
    EVENT(trace_tx_abort(tx.txn_id, error));
    (void)error;
    release();
}

static int publish(void) {
    for (int i = 0; i < tx.count; i++) {
        tx.entries[i].payload_crc = j_crc32(image[i], FS_BLOCK_SIZE);
        if (journal_write(FS_LOG_PAYLOAD_BLK + i, image[i],
                            TRACE_PHASE_LOG_PAYLOAD, tx.txn_id)) return -EIO;
    }
    uint8_t d[FS_BLOCK_SIZE];
    uint8_t c[FS_BLOCK_SIZE];
    int n = tx.count;
    for (int i = 0; i < FS_BLOCK_SIZE; i++) d[i] = 0;
    wr_le32(d + 0, J_DESC_MAGIC);
    wr_le32(d + 4, J_VERSION);
    wr_le64(d + 8, tx.txn_id);
    wr_le32(d + 16, (uint32_t)n);
    // d[20..24] stored_crc 此刻为 0，参与 CRC 计算（与 fsck 的清零规则一致）
    for (int i = 0; i < n; i++) {
        wr_le32(d + 32 + i * 8, tx.entries[i].target);
        wr_le32(d + 32 + i * 8 + 4, tx.entries[i].payload_crc);
    }
    uint32_t stored_crc = j_crc32(d, FS_BLOCK_SIZE);
    wr_le32(d + 20, stored_crc);
    if (journal_write(FS_LOG_DESC_BLK, d, TRACE_PHASE_LOG_DESC, tx.txn_id) < 0) return -EIO;

    for (int i = 0; i < FS_BLOCK_SIZE; i++) c[i] = 0;
    wr_le32(c + 0, J_COMMIT_MAGIC);
    wr_le32(c + 4, J_VERSION);
    wr_le64(c + 8, tx.txn_id);
    wr_le32(c + 16, (uint32_t)n);
    wr_le32(c + 20, stored_crc);              // commit.desc_crc == 描述符 stored_crc
    // c[24..28] commit_crc 此刻为 0，参与 CRC 计算
    wr_le32(c + 24, j_crc32(c, FS_BLOCK_SIZE));
    /* 屏障一：提交前保证描述符与全部后像有序。 */
    if (storage_fence()) return -EIO;
    /* 自尝试写提交标志起，失败只能停服，不能报告普通回滚。 */
    if (journal_write(FS_LOG_COMMIT_BLK, c, TRACE_PHASE_LOG_COMMIT, tx.txn_id))
        panic("IO_UNCERTAIN: 日志提交写失败");
    /* 屏障二：确认提交后才向外发布事件并安装。 */
    if (storage_fence()) panic("IO_UNCERTAIN: 提交屏障失败");
    ++commits;
    EVENT(trace_tx_committed(tx.txn_id));
    return 0;
}

int journal_commit(void) {
    require_owner();
    if (!tx.count) {
        journal_abort(-EINVAL);
        return 0;
    }
    if (direct_mode) {
        /* 同一事务预留和去重顺序，跳过日志区。首次尝试写盘后不可假报回滚。 */
        for (int i = 0; i < tx.count; ++i) {
            uint32_t target = tx.entries[i].target;
            if (journal_write(target, image[i], TRACE_PHASE_DIRECT_HOME, tx.txn_id))
                panic("IO_UNCERTAIN: 直接安装失败");
            bcache_invalidate(target);
        }
        if (storage_fence()) panic("IO_UNCERTAIN: 直接安装屏障失败");
        EVENT(trace_tx_clean(tx.txn_id));
        release();
        return 0;
    }
    int rc = publish();
    if (rc) return rc; /* 调用者仍持锁，恢复内存后再中止。 */
    int done = 0;
    if (install(0, &done)) panic("IO_UNCERTAIN: 安装或清零失败");
    EVENT(trace_tx_clean(tx.txn_id));
    release();
    return 0;
}

#ifdef JOURNAL_VERIFY
int journal_commit_crash(void) {
    require_owner();
    if (!tx.count) return -EINVAL;
    int rc = publish();
    if (rc) return rc;
    blocked = 1;
    release();
    return 0;
}
#endif
