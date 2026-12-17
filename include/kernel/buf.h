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
// journal commit/replay 后，目标块的盘上内容已与缓存一致，清对应条目的 dirty
void bcache_clear_dirty(const uint32_t *bnos, int n);
// 作废指定块号的缓存条目（不回写），journal 事务 abort 时用
void bcache_invalidate(const uint32_t *bnos, int n);
// 测试注入开关（默认 0，正常构建不受影响）
extern int buf_bwrite_force_fail;
extern int buf_read_force_fail;

void binit(void);

#endif
