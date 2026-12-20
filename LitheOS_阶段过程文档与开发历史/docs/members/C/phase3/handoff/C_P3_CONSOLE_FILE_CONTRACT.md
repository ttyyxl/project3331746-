# C→B Console 文件对象交接契约（第3阶段第2次上传）

日期：2026-12-18
来源：C（文件系统）
消费方：B（Shell / FD 层）
基线：A 的 UART RX 候选 `feat/a-p3-uart-rx @ 721d762`（`include/kernel/uart_rx.h`，256B 环形缓冲，
阻塞读 + 短读，A 侧已验证：600B 有序、睡眠/唤醒覆盖、dropped=0）
C 分支：`dev-C-p3-console`（A 基线 + C 已推送线 `240fa96`）
入口文件：`include/kernel/console.h`（契约摘要）、`kernel/console.c`（实现）、
`include/kernel/fs.h`（`FILE_TYPE_*` 枚举与 `struct file.type`）

## 1. 构造契约

```c
int file_new_console(uint32_t mode, struct file **out);
```

| 项 | 约定 |
|---|---|
| mode | `0`（O_RDONLY）= 仅输入；`2`（O_RDWR）= 输入 + 输出 |
| 其他模式 | 含 `O_WRONLY(1)`、`3`：一律 `-EINVAL`（console 拒绝只写打开） |
| 成功 | `*out` 得 `ref=1` 对象：`type=FILE_TYPE_CONSOLE(3)`、`ip=0`、`readable/writable` 按 mode、`offset` 恒 0 |
| 失败 | `*out` 保持不变；文件池耗尽 `-ENOMEM` |
| 来源 | V1 仅直接构造取得。FS 中无 `/dev/console` 路径节点（`open`/`open_create` 不可达）；由 B 构造后放入自己的 FD 表 |

## 2. 读契约

```c
int console_read(struct file *f, void *ubuf, size_t n);
```

| 项 | 约定 |
|---|---|
| 用户复制 | `ubuf` 为用户态地址。Console 层负责 `uaccess_check` 范围检查 + 256B 内核弹跳缓冲 + 分段 `copyout`（"用户复制由 Console 层负责"，B 不直碰 RX 环） |
| 阻塞 | `n>0` 且 RX 环为空时阻塞至有输入（A 的 `proc_sleep`/中断唤醒协议，不轮询、不忙等） |
| 短读 | **支持短读**：有数据即返回，`0 < r <= n`。交互语义——不替调用方"凑满 n"。B 按返回值累加（`while (got < want) got += console_read(...)`） |
| EOF | 无：`n>0` 不会返回 0；`n=0` 返回 0（fd/type/mode 门控仍执行） |
| offset | 无共享读位置，`f->offset` 恒 0，不可 seek |
| -EFAULT | 用户范围无效时返回 `-EFAULT`；本次已读出的环内字节被消费（RX 是流，无"退回"），无其他状态副作用 |

错误码：`-EBADF`（`type≠FILE_TYPE_CONSOLE` 或 mode 缺读权）/ `-EINVAL`（构造期模式非法的遗留门控）/
`-EPERM`（无当前进程或用户地址空间）/ `-EFAULT`（用户范围无效）/ `-EAGAIN`（RX 未初始化；
`UART_INPUT=1` 构建中不会发生）。

## 3. 写契约

```c
int console_write(struct file *f, const void *ubuf, size_t n);
```

| 项 | 约定 |
|---|---|
| 用户复制 | `ubuf` 为用户态地址。Console 层 `uaccess_check` + `copyin`，按 128B 短段送 UART TX（单 hart 短段内不可抢占，防半行撕裂） |
| 返回 | 写入字节数；`n=0` 返回 0 |
| 中途失败 | copy-in 中途失败返回已完成的正字节数（`0 < r < n`）；仅一字节都未完成时返回负错误 |
| 回显 | raw，无回显、无 `^D`/退格/行编辑——Shell 层职责（B） |

错误码：`-EBADF` / `-EINVAL` / `-EPERM` / `-EFAULT`。

## 4. 引用与关闭契约

- `file_get` / `file_put` 与文件层共用；构造得 `ref=1`。
- **末次 `file_put` 即关闭**：console 对象无 inode 释放、无锁、无待释放资源，**没有**独立 close 调用，也没有需要调用的清理函数。
- 多个 fd 可引用同一 console 对象：共享同一 RX 环，无 per-fd 缓冲（V1 只有一个 console 对象）。

## 5. 锁契约（B 必须遵守）

1. `console_read` 可能阻塞。B 的调用序列必须是：
   `fd_get`（FD 表自旋锁内取文件引用）→ **释放 FD 表自旋锁** → 再调 `console_read`。
   禁止持有下列任一锁调用：FD 表自旋锁 / `io_mutex` / `fs_lock` / buffer 锁。
2. Console 层不跨阻塞读持有 `io_mutex`/`fs_lock`/buffer 锁；`console_read` 返回（无论成败）时不持有任何上述锁。
3. `console_write` 非阻塞（UART TX 为短段轮询发送），但 B 同样以"无上述锁"状态调用，保持调用规约一致。
4. 对 A 的接口要求（已满足）：`uart_read()` 接受内核缓冲（Console 的 256B 弹跳），
   支持短读与空读阻塞，调用前不持有任何锁——Console 层在调用 `uart_read` 前未持任何 file/inode/FS/buffer 锁。

## 6. B 的 Shell 集成清单

1. Shell 启动时 `file_new_console(O_RDWR, &f)`，把 `f` 放入 FD 表（建议 fd 0/1/2 指向同一对象）。
2. `sys_read`/`sys_write` 先按 `f->type` 分发：
   `FILE_TYPE_CONSOLE(3)` → `console_read`/`console_write`；
   `FILE_TYPE_REG(1)` → `fs_fread`/`fs_fwrite`；
   其余（`NONE(0)`/`DIR(2)`/`PIPE(4)`）→ `-EBADF`。
3. 不要对 console 对象调用 `fs_fread`/`fs_fwrite`/`fs_pread`：会经 `ip==0` 守卫返回 `-EINVAL`，
   不是 console 的读写路径。
4. stat/getdents：V1 fs 层没有基于 file 对象的 fstat/getdents 接口；console 无 inode，
   永不出现于 `fs_dir_foreach` 目录遍历。
5. 输入终止（`^D`/EOF 提示）与行编辑由 B 的 Shell 自行实现（raw 无回显）。

## 7. 未实现项（V2 候选）

- raw 无回显/行编辑（B Shell 职责，非 console 对象能力）。
- `console_write` 中途 copy-in 失败注入未测试：V1 无法构造确定性的"已映射→未映射"跨界用户地址，
  注入不可靠；`uaccess_check`/`copyin`/`copyout` 语义由 A 侧已验证的 trap/uaccess 测试背书。
- 多 console 对象与流的背压/流控（V1 仅一个对象、256B 环，dropped 计数可由 `uart_rx_dropped()` 查询）。

## 8. 验证摘要

| 项 | 结果 |
|---|---|
| 生产构建 | `normal`、`normal UART_INPUT=1`、`bc-fs-probe UART_INPUT=1 CONSOLE_VERIFY=1`、`bc-fs-regression` 均 `-Wall -Wextra -Werror` 0 告警 |
| 生产配置守卫 | `CONSOLE_VERIFY=1` 且 `UART_INPUT=0` → 构建拒绝；`normal` 模式 + `CONSOLE_VERIFY=1` → 构建拒绝（console.c 仅 bc-* 模式编译） |
| FS 回归门禁 | `bc-fs-regression` 实跑 `PASS=98 FAIL=0`（含末尾 `/` 与写失败路径 11 条断言） |
| Console 探针 | 内核态 10 项断言 × 2 次独立运行全部 PASS：构造/模式拒绝/门控与 n=0/引用计数/用户 scratch/300B 有序+短读+空读唤醒/写 26B/EFAULT 读写/`uart_rx_dropped()==0`/末次 put 关闭 |
| 真实输入链路 | 外部脚本（`tools/console_verify_feed.py`）向 QEMU stdio 喂 300B 模式字节，内核经 UART RX 环读回并逐字节校验通过 |

日志清单与运行环境见 `docs/devlog/成员C第3阶段第2次上传过程记录.md`。
