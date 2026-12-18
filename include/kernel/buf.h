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
// 定点注入：仅指定块号的 bread 视为读失败（0 = 关闭）。
// 与全局 buf_read_force_fail（所有读都失败）不同，可单独证明
// “新块分配后读失败回滚”“跨块写前块成功后块失败”两条路径。
extern int buf_read_fail_block;

void binit(void);

#endif
