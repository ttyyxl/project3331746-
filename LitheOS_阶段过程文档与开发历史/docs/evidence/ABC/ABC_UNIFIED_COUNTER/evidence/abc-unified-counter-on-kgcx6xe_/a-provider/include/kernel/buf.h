#ifndef LITHEOS_BUF_H
#define LITHEOS_BUF_H
#include <stdint.h>

#define BSIZE 512
#define NBUF  64 // V1 §2，事务最多固定 16 块

struct buf {
    int valid;
    int dirty;
    uint32_t bno;
    uint8_t data[BSIZE];
};

struct buf* bread(uint32_t bno);
int bwrite(struct buf* b);
void bcache_invalidate(uint32_t bno);
// 测试注入开关（默认 0，正常构建不受影响）
extern int buf_bwrite_force_fail;
extern int buf_read_force_fail;
// 定点注入：仅指定块号的 bread 视为读失败（0 = 关闭）。
// 与全局 buf_read_force_fail（所有读都失败）不同，可单独证明
// “新块分配后读失败回滚”“跨块写前块成功后块失败”两条路径。
extern int buf_read_fail_block;

#ifdef B_C_FS
/* C 内部接口，成功后持有槽引用和内容锁，必须配对释放。 */
int buf_hold(uint32_t bno, struct buf **out);
void buf_drop(struct buf *b);
#endif
void binit(void);

#endif
