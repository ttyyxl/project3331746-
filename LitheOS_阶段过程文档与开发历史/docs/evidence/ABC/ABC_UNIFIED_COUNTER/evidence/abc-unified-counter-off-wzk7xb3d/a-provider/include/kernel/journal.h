#ifndef LITHEOS_JOURNAL_H
#define LITHEOS_JOURNAL_H
#include <stdint.h>

/* C 内部适配层。仅挂载时恢复，事务覆盖整个文件系统修改。 */
void journal_counts(uint64_t *, uint64_t *, uint64_t *, uint64_t *);
void journal_set_direct(int enabled);
int journal_replay(void);
int journal_begin(uint64_t op_id);
int journal_commit(void);
void journal_abort(int error);
int journal_active(void);
int journal_log(uint32_t bno, const uint8_t *data);
struct buf;
void journal_touch(struct buf *b);
int journal_pinned(const struct buf *b);
int journal_accessible(void);
#ifdef JOURNAL_VERIFY
int journal_commit_crash(void);
#endif
#endif
