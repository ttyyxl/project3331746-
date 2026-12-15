#include <stdint.h>
#include "kernel/buf.h"
#include "kernel/block.h"

static struct buf bcache[NBUF];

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
    if (b->dirty) bwrite(b);
    b->bno = bno;
    if (block_read(bno, b->data) < 0) {
        while(1);
    }
    b->valid = 1;
    b->dirty = 0;
    return b;
}

void bwrite(struct buf* b) {
    if (b->valid && b->dirty) {
        // 调用 A 的写接口
        block_write(b->bno, b->data);
        b->dirty = 0;
    }
}
