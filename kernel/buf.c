#ifdef B_C_FS
#include "kernel/journal.h"
#include "kernel/sync.h"
#include "shared/fs_disk.h"
#include "uapi/errno.h"
#endif
#include <stdint.h>
#include "kernel/buf.h"
#include "kernel/block.h"
#include "kernel/panic.h"

static struct buf bcache[NBUF];

// 测试注入开关：main.c 可临时设为 1 强制 block_write 返回失败，
// 用于验证写失败驱逐路径是否在覆盖原脏块前 panic。
int buf_bwrite_force_fail = 0;
// 测试注入开关：强制 bread 返回 0，用于验证数据路径的 -EIO 语义。
int buf_read_force_fail = 0;

// 测试注入开关：bread(块号 == buf_read_fail_block) 强制返回 0（0 = 关闭）。
// 定点注入单个块的读失败，用于证明全局开关无法隔离的两条路径：
// 1) fs_write 新块 block_alloc 成功后读该块失败 → 位图/direct 回滚；
// 2) 跨块写前块成功、后块（新块）失败 → 部分写返回字节数与持久化语义。
int buf_read_fail_block = 0;

#ifdef B_C_FS
static struct spinlock cache_lock;
static struct mutex contents[NBUF];
static unsigned refs[NBUF];
#endif

void binit(void) {
#ifdef B_C_FS
    spin_init(&cache_lock, "bcache");
    for (int i = 0; i < NBUF; ++i) {
        if (refs[i]) panic("仍有缓存引用，禁止重新初始化");
        mutex_init(&contents[i], "buffer");
    }
#endif
    for (int i = 0; i < NBUF; i++) {
        bcache[i].valid = 0;
        bcache[i].dirty = 0;
        bcache[i].bno = 0;
    }
}

#ifdef B_C_FS
/* 先在短锁下发布块号和引用，再等待内容锁。并发首次读取共享同一槽。
 * 读失败时保持无效，等待者取得锁后可重新读盘。 */
int buf_hold(uint32_t bno, struct buf **out) {
    if (!out) return -EINVAL;
    *out = 0;
    if (bno >= FS_TOTAL_BLOCKS) return -EINVAL;
    if (!journal_accessible()) return -EBUSY;
    if (buf_read_force_fail || (buf_read_fail_block &&
        bno == (uint32_t)buf_read_fail_block)) return -EIO;
    spin_lock(&cache_lock);
    int slot = -1, empty = -1, victim = -1;
    for (int i = 0; i < NBUF; ++i) {
        struct buf *b = &bcache[i];
        if ((refs[i] || b->valid) && b->bno == bno) {
            slot = i;
            break;
        }
        if (refs[i] || b->dirty || journal_pinned(b)) continue;
        if (!b->valid && empty < 0) empty = i;
        victim = i;
    }
    if (slot < 0) {
        slot = empty >= 0 ? empty : victim;
        if (slot < 0) {
            spin_unlock(&cache_lock);
            return -ENOMEM;
        }
        bcache[slot].bno = bno;
        bcache[slot].valid = 0;
    }
    ++refs[slot];
    spin_unlock(&cache_lock);
    mutex_lock(&contents[slot]);
    struct buf *b = &bcache[slot];
    if (!b->valid) {
        if (block_read(bno, b->data) < 0) {
            buf_drop(b);
            return -EIO;
        }
        b->valid = 1;
    }
    *out = b;
    return 0;
}

void buf_drop(struct buf *b) {
    int i = (int)(b - bcache);
    mutex_unlock(&contents[i]);
    spin_lock(&cache_lock);
    if (!refs[i]) panic("重复释放缓存引用");
    --refs[i];
    spin_unlock(&cache_lock);
}

/* 兼容旧元数据调用。仅允许启动期独占或受 fs_lock 保护的短期借用。 */
struct buf *bread(uint32_t bno) {
    struct buf *b;
    if (buf_hold(bno, &b)) return 0;
    buf_drop(b);
    return b;
}
#else
// 读取一个磁盘块到缓存。
// 成功返回槽指针；读盘失败返回 0（不 panic）——由调用者分层处理：
//   元数据路径（位图 / inode / 目录项）视为不可恢复，立即停机；
//   文件数据路径向上返回 -EIO。
struct buf* bread(uint32_t bno) {
    if (buf_read_force_fail) return 0;   // 测试注入：模拟读盘失败
    if (buf_read_fail_block != 0 &&
        bno == (uint32_t)buf_read_fail_block)   // 定点注入：仅指定块号读失败
        return 0;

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
    // 3. 缓存满：从尾部向前选择未被事务固定的槽。
    //    启动阶段独占，进程态由上层 fs_lock 串行化；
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

#endif

// 写回。成功（含无脏数据）返回 0；失败返回负值并保留 dirty。
int bwrite(struct buf* b) {
    if (b->valid && b->dirty) {
        int r;
        if (buf_bwrite_force_fail) {
            r = -1;   // 测试注入：假装写失败
#ifdef B_C_FS
        } else if (journal_active()) {
            r = journal_log(b->bno, b->data);
#endif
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

void bcache_invalidate(uint32_t bno) {
    for (int i = 0; i < NBUF; i++)
        if (bcache[i].valid && bcache[i].bno == bno)
            bcache[i].valid = bcache[i].dirty = 0;
}
