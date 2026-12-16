#ifndef LITHEOS_BUF_H
#define LITHEOS_BUF_H
#include <stdint.h>

#define BSIZE 512
#define NBUF  30 // 第一阶段先给 30 个缓存块

struct buf {
    int valid;
    int dirty;
    uint32_t bno;
    uint8_t data[BSIZE];
};

struct buf* bread(uint32_t bno);
int bwrite(struct buf* b);
// 测试注入开关（默认 0，正常构建不受影响）
extern int buf_bwrite_force_fail;
extern int buf_read_force_fail;

void binit(void);

#endif
