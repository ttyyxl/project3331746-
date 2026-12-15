#include <stdint.h>
#include "kernel/buf.h"
#include "kernel/block.h"
#include "kernel/uart.h"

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
                // 读盘失败无恢复路径：打印诊断后停机，便于定位
                uart_puts("PANIC: bread 读盘失败\n");
                while(1);
            }
            b->valid = 1;
            b->dirty = 0;
            return b;
        }
    }
    // 3. 缓存满：驱逐最后一个槽。bwrite 是同步写穿，
    //    盘上副本总是最新的，直接覆盖安全。
    // 调用契约：固定槽 + 驱逐写穿，无引用计数与锁。安全性依赖
    //    两点（当前均成立，改动时必须保持）：
    //    1) 单 hart 且内核态不可重入，不存在并发/重入的 bread；
    //    2) 调用者不得在持有 buf* 期间再发起 bread（嵌套调用
    //       可能恰好驱逐 bcache[NBUF-1] 使该指针失效）。fs.c 全部
    //       调用点均为"bread -> 用 -> bwrite/丢弃"的同步序列。
    b = &bcache[NBUF - 1];
    if (b->dirty) bwrite(b);
    b->bno = bno;
    if (block_read(bno, b->data) < 0) {
        uart_puts("PANIC: bread 读盘失败\n");
        while(1);
    }
    b->valid = 1;
    b->dirty = 0;
    return b;
}

void bwrite(struct buf* b) {
    if (b->valid && b->dirty) {
        // 调用 A 的写接口；只有写成功才清 dirty，
        // 失败时保留 dirty，下次驱逐会重试写
        if (block_write(b->bno, b->data) == 0) b->dirty = 0;
    }
}
