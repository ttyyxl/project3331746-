#ifndef LITHEOS_JOURNAL_H
#define LITHEOS_JOURNAL_H

#include <stdint.h>

// LitheOS V1 日志区（块 2..19）：commit 记录 + 描述符 + 16 个 payload 块。
// 磁盘格式与 A 的 tools/fsck/journal.py 逐字节一致：
//   块 2 全零          -> EMPTY（干净）
//   块 2 有合法 commit -> RECOVERY_REQUIRED（replay payload -> target）
//
// 崩溃语义（后像日志 + 目标延迟写）：
//   事务内 bwrite 只把块的新像写入 payload，目标块不落盘；
//   commit 先写描述符与 commit 记录（原子开关），再 replay payload -> target，
//   最后清空日志区。commit 记录落盘前崩溃 -> 磁盘仍为事务前状态；
//   落盘后崩溃 -> 下次启动 journal_replay 用 payload 复原目标块。

// 崩溃恢复：fs_init 在校验超块之后、加载根 inode 之前调用。
// 返回 0 = 干净或已重放；-EINVAL = 日志损坏、无法恢复（拒绝挂载）；-EIO = 读盘失败。
int journal_replay(void);

// 盘上日志状态：0 = EMPTY，1 = RECOVERY_REQUIRED，负值 = -EIO。
int journal_state(void);

// 事务接口
int  journal_active(void); // 1 = 事务进行中
int  journal_begin(void);  // 0 成功；-EBUSY 已在事务中
void journal_commit(void); // 空事务（未记录任何块）为 no-op；否则 描述符+commit -> replay -> 清区
void journal_abort(void);  // 丢弃事务：清内存态并丢弃已记录的缓存块（盘上目标未变）

// 由 bwrite 调用：事务进行中时记录指定块的新像（同目标去重，payload 与 CRC 更新）。
void journal_log(uint32_t bno, const uint8_t *data);

// 测试钩子：只写 描述符 + commit 记录，不做 replay 与清区，
// 等价于"commit 记录落盘后、replay 前"的断电。返回 0 成功；-EINVAL 无事务；-EIO 写失败。
int journal_commit_crash(void);

#endif
