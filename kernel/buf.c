#include <stdint.h>
#include "kernel/buf.h"
#include "kernel/block.h"
#include "kernel/panic.h"

static struct buf bcache[NBUF];

// 测试注入开关：main.c 可临时设为 1 强制 block_write 返回失败，
// 用于验证写失败驱逐路径是否在覆盖原脏块前 panic。
int buf_bwrite_force_fail = 0;

void binit(void) {
    for (int i = 0; i < NBUF; i++) {
        bcache[i].valid = 0;
        bcache[i].dirty = 0;
        bcache[i].bno = 0;
    }
}

struct buf* bread(uint32_t bno) {
    struct buf *b;
    // 1. 先在缓存里找
    for (b = bcache; b < bcache + NBUF; b++) {
        if (b->valid && b->bno == bno) {
            return b;
        }
    }
    // 2. 没找到，找个空闲的
    for (b = bcache; b < bcache + NBUF; b++) {
        if (!b->valid) {
            b->bno = bno;
            // 直接调用 A 的接口，注意传入 b->data (512字节)
            if (block_read(bno, b->data) < 0) {
                // 为了不卡死内核，这里可以写个简单的死循环或者 return 0
                while(1);
            }
            b->valid = 1;
            b->dirty = 0;
            return b;
        }
    }
    // 3. 缓存满：驱逐最后一个槽。bwrite 是同步写穿，
    //    盘上副本总是最新的，直接覆盖安全。
    b = &bcache[NBUF - 1];
    if (b->dirty && bwrite(b) != 0) {
        // 写回失败：原脏块的 bno/data/dirty 都没被动过，立即 panic，
        // 不能继续执行下面的 b->bno = bno —— 否则盘上该块丢失，
        // 且原脏数据被新读进来的数据替换。
        panic("bread 驱逐写回失败，原脏数据未覆盖");
    }
    b->bno = bno;
    if (block_read(bno, b->data) < 0) {
        while(1);
    }
    b->valid = 1;
    b->dirty = 0;
    return b;
}

int bwrite(struct buf* b) {
    if (b->valid && b->dirty) {
        int r;
        if (buf_bwrite_force_fail) {
            r = -1;   // 测试注入：假装写失败
        } else {
            r = block_write(b->bno, b->data);
        }
        if (r == 0) {
            b->dirty = 0;
        }
        // r != 0 时：保留 dirty，等待下次驱逐重试或显式 panic。
        // 清 dirty 会导致内存修改永久丢失。
        return r;
    }
    return 0;   // 无脏数据：算"成功"，调用者可继续
}
