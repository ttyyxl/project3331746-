#include <stdint.h>
#include "kernel/buf.h"
#include "kernel/block.h"
#include "kernel/panic.h"
#include "kernel/journal.h"
#include "shared/fs_disk.h"

static struct buf bcache[NBUF];

// 测试注入开关：main.c 可临时设为 1 强制 block_write 返回失败，
// 用于验证写失败驱逐路径是否在覆盖原脏块前 panic。
int buf_bwrite_force_fail = 0;
// 测试注入开关：强制 bread 返回 0，用于验证数据路径的 -EIO 语义。
int buf_read_force_fail = 0;

void binit(void) {
    for (int i = 0; i < NBUF; i++) {
        bcache[i].valid = 0;
        bcache[i].dirty = 0;
        bcache[i].bno = 0;
    }
}

// 读取一个磁盘块到缓存。
// 成功返回槽指针；读盘失败返回 0（不 panic）——由调用者分层处理：
//   元数据路径（位图 / inode / 目录项）视为不可恢复，立即停机；
//   文件数据路径向上返回 -EIO。
struct buf* bread(uint32_t bno) {
    if (buf_read_force_fail) return 0;   // 测试注入：模拟读盘失败

    struct buf *b;
    // 1. 命中缓存
    for (b = bcache; b < bcache + NBUF; b++) {
        if (b->valid && b->bno == bno) {
            return b;
        }
    }
    // 2. 空闲槽
    for (b = bcache; b < bcache + NBUF; b++) {
        if (!b->valid) {
            b->bno = bno;
            if (block_read(bno, b->data) < 0) {
                b->bno = 0;          // 保持 !valid，该槽可继续复用
                return 0;
            }
            b->valid = 1;
            b->dirty = 0;
            return b;
        }
    }
    // 3. 缓存满：驱逐最后一个槽。
    //    契约：单 hart 且内核态不可重入，不存在并发/重入 bread；
    //    调用者不得在持有 buf* 期间再次 bread（可能驱逐该槽使指针失效）。
    b = &bcache[NBUF - 1];
    if (b->dirty && bwrite(b) != 0) {
        // 写回失败绝不能继续覆盖：否则盘上该块丢失、内存脏数据被新数据替换
        panic("bread 驱逐写回失败，原脏数据未覆盖");
    }
    b->bno = bno;
    if (block_read(bno, b->data) < 0) {
        // 旧数据已成功写穿盘，该槽可直接作废
        b->valid = 0;
        b->dirty = 0;
        b->bno = 0;
        return 0;
    }
    b->valid = 1;
    b->dirty = 0;
    return b;
}

// 写回。成功（含无脏数据）返回 0；失败返回负值并保留 dirty。
int bwrite(struct buf* b) {
    if (b->valid && b->dirty) {
        // 事务进行中：目标块延迟落盘，新像先记入日志 payload。
        // commit 记录落盘前崩溃 -> 磁盘仍为事务前状态；
        // 落盘后崩溃 -> 下次启动 journal_replay 用 payload 复原目标块。
        // （日志区块 2..19 不经过 bwrite，见 kernel/journal.c。）
        if (journal_active() && b->bno >= FS_INODE_START) {
            journal_log(b->bno, b->data);
            return 0;
        }
        int r;
        if (buf_bwrite_force_fail) {
            r = -1;   // 测试注入：假装写失败
        } else {
            r = block_write(b->bno, b->data);
        }
        if (r == 0) {
            b->dirty = 0;
        }
        // r != 0：保留 dirty，等待下次驱逐重试或由调用者 panic
        return r;
    }
    return 0;
}

void bcache_clear_dirty(const uint32_t *bnos, int n) {
    for (int i = 0; i < NBUF; i++)
        for (int k = 0; k < n; k++)
            if (bcache[i].valid && bcache[i].bno == bnos[k])
                bcache[i].dirty = 0;
}

void bcache_invalidate(const uint32_t *bnos, int n) {
    for (int i = 0; i < NBUF; i++)
        for (int k = 0; k < n; k++)
            if (bcache[i].valid && bcache[i].bno == bnos[k])
                bcache[i].valid = 0;
}
