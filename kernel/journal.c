#include "kernel/journal.h"
#include "kernel/buf.h"
#include "kernel/block.h"
#include "kernel/panic.h"
#include "shared/fs_disk.h"
#include "uapi/errno.h"
#include <stdint.h>

// ---------------- 磁盘格式（与 tools/fsck/journal.py 严格对应） ----------------
// commit 记录（块 2，512B）：<IIQIIII>
//   0  magic u32 = 0x4c434f4d
//   4  version u32 = 1
//   8  txn_id u64
//  16  count u32（1..16）
//  20  desc_crc u32（必须等于描述符的 stored_crc）
//  24  commit_crc u32（整块 CRC32，计算时 24..28 清零）
//  28  flags u32 = 0
//  32..512 全零
// 描述符（块 3，512B）：头 <IIQIIQ>
//   0  magic u32 = 0x4c444553
//   4  version u32 = 1
//   8  txn u64（必须等于 commit 的 txn_id）
//  16  count u32（必须等于 commit 的 count）
//  20  stored_crc u32（整块 CRC32，计算时 20..24 清零）
//  24  reserved u64 = 0
//   32 起 count 个条目 <II>：target u32（20..32767，不可重复）、payload_crc u32
//  32+count*8 .. 512 全零
// payload：块 4..19，第 i 块是第 i 个目标块的完整新像。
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

static uint8_t jbuf[FS_BLOCK_SIZE]; // 整块暂存（避免大栈帧）

// 与 fs.c 相同的标准 CRC-32（IEEE，反射 0xEDB88320），对应 Python zlib.crc32。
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

// 日志区（块 2..19）由本模块独占，一律绕过快照盘（bcache）直接读写：
// 该区域永远不是文件系统数据，进缓存只会造成双写分叉。

// ---------------- 状态与恢复 ----------------

int journal_state(void) {
    if (block_read(FS_LOG_COMMIT_BLK, jbuf) < 0) return -EIO;
    return all_zero(jbuf, 0, FS_BLOCK_SIZE) ? 0 : 1;
}

// 恢复：逐字段校验后 replay payload -> target，再清空日志区（块 2..19）。
// 校验规则与 A 的 fsck 完全一致；任何一项不满足都返回 -EINVAL 拒绝挂载，
// 损坏的日志绝不参与重放（重放坏数据比停机更危险）。
int journal_replay(void) {
    uint8_t c[FS_BLOCK_SIZE];
    uint8_t d[FS_BLOCK_SIZE];
    uint32_t target[FS_LOG_CAPACITY];

    if (block_read(FS_LOG_COMMIT_BLK, c) < 0) return -EIO;
    if (all_zero(c, 0, FS_BLOCK_SIZE)) {
        if (tx.txn_id == 0) tx.txn_id = 1; // 全新系统从 1 开始
        return 0;
    }

    // commit 记录校验
    if (rd_le32(c + 0) != J_COMMIT_MAGIC) return -EINVAL;
    if (rd_le32(c + 4) != J_VERSION) return -EINVAL;
    uint64_t txn = rd_le64(c + 8);
    uint32_t count = rd_le32(c + 16);
    uint32_t desc_crc = rd_le32(c + 20);
    uint32_t commit_crc = rd_le32(c + 24);
    if (rd_le32(c + 28) != 0) return -EINVAL;          // flags
    if (count < 1 || count > FS_LOG_CAPACITY) return -EINVAL;
    if (!all_zero(c, 32, FS_BLOCK_SIZE)) return -EINVAL;
    c[24] = c[25] = c[26] = c[27] = 0;                  // commit_crc 字段清零再算
    if (j_crc32(c, FS_BLOCK_SIZE) != commit_crc) return -EINVAL;

    // 描述符校验
    if (block_read(FS_LOG_DESC_BLK, d) < 0) return -EIO;
    if (rd_le32(d + 0) != J_DESC_MAGIC) return -EINVAL;
    if (rd_le32(d + 4) != J_VERSION) return -EINVAL;
    if (rd_le64(d + 8) != txn) return -EINVAL;
    uint32_t dcount = rd_le32(d + 16);
    uint32_t stored_crc = rd_le32(d + 20);
    if (rd_le64(d + 24) != 0) return -EINVAL;           // reserved
    if (dcount != count) return -EINVAL;
    if (!all_zero(d, 32 + (int)count * 8, FS_BLOCK_SIZE)) return -EINVAL;
    d[20] = d[21] = d[22] = d[23] = 0;                  // stored_crc 字段清零再算
    if (j_crc32(d, FS_BLOCK_SIZE) != stored_crc) return -EINVAL;
    if (desc_crc != stored_crc) return -EINVAL;

    // 条目校验 + 逐条重放（重放是幂等的：中途崩溃下次启动从头再来）
    for (uint32_t i = 0; i < count; i++) {
        uint32_t t = rd_le32(d + 32 + (int)i * 8);
        uint32_t pc = rd_le32(d + 32 + (int)i * 8 + 4);
        if (t < FS_INODE_START || t >= FS_TOTAL_BLOCKS) return -EINVAL;
        for (uint32_t k = 0; k < i; k++)
            if (target[k] == t) return -EINVAL;
        if (block_read(FS_LOG_PAYLOAD_BLK + i, jbuf) < 0) return -EIO;
        if (j_crc32(jbuf, FS_BLOCK_SIZE) != pc) return -EINVAL;
        target[i] = t;
        if (block_write(t, jbuf) < 0) return -EIO;      // payload -> target
    }

    // 清空日志区（块 2..19），恢复 EMPTY
    for (int i = 0; i < FS_BLOCK_SIZE; i++) jbuf[i] = 0;
    for (uint32_t b = FS_LOG_COMMIT_BLK; b < FS_INODE_START; b++)
        if (block_write(b, jbuf) < 0) return -EIO;

    // 快照盘同步：目标块的缓存副本内容与盘已一致，清 dirty 防重复落盘
    bcache_clear_dirty(target, (int)count);

    if (tx.txn_id <= txn) tx.txn_id = txn + 1;
    return 0;
}

// ---------------- 事务操作 ----------------

int journal_active(void) { return tx.active; }

int journal_begin(void) {
    if (tx.active) return -EBUSY;
    if (tx.txn_id == 0) tx.txn_id = 1;
    tx.active = 1;
    tx.count = 0;
    return 0;
}

// 记录块新像：同事务内同一目标去重（覆盖旧 payload、刷新 CRC），
// 保证描述符条目唯一（fsck 对重复 target 判损坏）。
void journal_log(uint32_t bno, const uint8_t *data) {
    if (!tx.active) panic("journal_log: 不在事务中");
    if (bno < FS_INODE_START || bno >= FS_TOTAL_BLOCKS)
        panic("journal_log: 目标块号非法");
    for (int i = 0; i < tx.count; i++) {
        if (tx.entries[i].target == bno) {
            if (block_write(FS_LOG_PAYLOAD_BLK + i, data) < 0)
                panic("journal payload 写失败");
            tx.entries[i].payload_crc = j_crc32(data, FS_BLOCK_SIZE);
            return;
        }
    }
    if (tx.count >= FS_LOG_CAPACITY) panic("journal payload 容量超出");
    int i = tx.count++;
    tx.entries[i].target = bno;
    tx.entries[i].payload_crc = j_crc32(data, FS_BLOCK_SIZE);
    if (block_write(FS_LOG_PAYLOAD_BLK + i, data) < 0)
        panic("journal payload 写失败");
}

// 构建并落盘 描述符 + commit 记录。commit 记录是原子开关：
// 它写成功之前磁盘保持事务前状态；写成功之后任何崩溃都能靠它恢复。
static int j_write_record(void) {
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
    if (block_write(FS_LOG_DESC_BLK, d) < 0) return -EIO;

    for (int i = 0; i < FS_BLOCK_SIZE; i++) c[i] = 0;
    wr_le32(c + 0, J_COMMIT_MAGIC);
    wr_le32(c + 4, J_VERSION);
    wr_le64(c + 8, tx.txn_id);
    wr_le32(c + 16, (uint32_t)n);
    wr_le32(c + 20, stored_crc);              // commit.desc_crc == 描述符 stored_crc
    // c[24..28] commit_crc 此刻为 0，参与 CRC 计算
    wr_le32(c + 24, j_crc32(c, FS_BLOCK_SIZE));
    if (block_write(FS_LOG_COMMIT_BLK, c) < 0) return -EIO;
    return 0;
}

// replay payload -> target（原始读写），并同步快照盘、清空日志区。
static void j_replay_and_clear(void) {
    int n = tx.count;
    for (int i = 0; i < n; i++) {
        if (block_read(FS_LOG_PAYLOAD_BLK + i, jbuf) < 0)
            panic("journal payload 读失败");
        if (block_write(tx.entries[i].target, jbuf) < 0)
            panic("journal replay 写失败");
    }
    uint32_t target[FS_LOG_CAPACITY];
    for (int i = 0; i < n; i++) target[i] = tx.entries[i].target;
    bcache_clear_dirty(target, n);
    for (int i = 0; i < FS_BLOCK_SIZE; i++) jbuf[i] = 0;
    for (uint32_t b = FS_LOG_COMMIT_BLK; b < FS_INODE_START; b++)
        if (block_write(b, jbuf) < 0) panic("journal 清区写失败");
}

void journal_commit(void) {
    if (!tx.active) panic("journal_commit: 不在事务中");
    if (tx.count > 0) {
        if (j_write_record() != 0) panic("journal commit 记录写失败");
        j_replay_and_clear();
    }
    tx.active = 0;
    tx.count = 0;
}

// 丢弃事务：已记录的目标块从未落盘，直接作废 payload（无 commit 记录即 EMPTY）。
// 同时丢弃这些块的缓存副本，让后续 bread 重新读盘，保证内存不残留废弃新像。
void journal_abort(void) {
    if (!tx.active) panic("journal_abort: 不在事务中");
    uint32_t target[FS_LOG_CAPACITY];
    for (int k = 0; k < tx.count; k++) target[k] = tx.entries[k].target;
    bcache_invalidate(target, tx.count);
    tx.active = 0;
    tx.count = 0;
}

// 测试钩子：只落盘 描述符 + commit 记录，不 replay、不清区。
int journal_commit_crash(void) {
    if (!tx.active) return -EINVAL;
    int r = 0;
    if (tx.count > 0) r = j_write_record();
    tx.active = 0;
    tx.count = 0;
    return r;
}
