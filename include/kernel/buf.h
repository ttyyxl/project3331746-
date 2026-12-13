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
void bwrite(struct buf* b);
void binit(void);

#endif
