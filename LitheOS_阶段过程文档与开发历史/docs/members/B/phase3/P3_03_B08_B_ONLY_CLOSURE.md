# P3-03-B08：B 独立进程等待边界与系统调用回归

## 1. 工作包定位

本工作包将成员 B 第三阶段仍可独立完成的进程生命周期边界修复、PS/MEMINFO 系统调用边界回归，以及既有 Exec 专项验收收拢到一次交付中。

本次基于 `dev-B-phase3` 的 `d8fc2654d0a3c8e6a40d4f51a39eb9bbf603b4d6` 源码快照制作。仅修改 B 所有的 `kernel/proc.c` 和测试代码；不修改冻结 UAPI、A 的架构/内存管理生产代码或 C 的文件系统生产代码。

## 2. 修复的问题：WAIT 混合子进程场景

### 2.1 原有问题

原 `proc_wait()` 在扫描父进程的子进程时，只要发现一个已经完成 B/A 执行资源回收、但仍持有 C-owned FD/cwd 引用的 ZOMBIE，就会记录 `blocked_by_c_resources`。当扫描中没有立即可回收的 ZOMBIE 时，原实现会直接返回 `-ENOTSUP`。

该判断遗漏了另一种情况：同一父进程还存在 RUNNABLE、RUNNING、SLEEPING，或正在完成退出回收的其他子进程。此时 `wait()` 应继续等待这些子进程，而不是被某一个资源受阻的兄弟进程提前终止。

### 2.2 修复策略

增加 `has_pending_child` 状态：

- 子进程尚未进入可回收 ZOMBIE，或其退出资源仍在回收/保留过程中，记为 pending。
- 已经完全退出但仍持有 C-owned FD/cwd 的 ZOMBIE，单独记为资源受阻。
- 发现可正常回收的 ZOMBIE，仍优先回收并返回其 PID。
- 仅当不存在可回收 ZOMBIE、没有 pending 子进程，且剩余子进程全部因 C-owned 资源受阻时，才返回 `-ENOTSUP`。
- 仍使用原有 `wait_lock -> table_lock` 条件锁顺序和 `proc_sleep()`，不改变丢失唤醒保护。

### 2.3 新增 Host 回归场景

新增真实 `kernel/proc.c` + `kernel/runqueue.c` Host 协议测试：

1. 创建一个子进程并使其退出，确认成为 ZOMBIE。
2. 给该 ZOMBIE 设置模拟 C-owned FD 引用，使其暂时不能被最终回收。
3. 再创建一个仍在运行的兄弟子进程。
4. 父进程调用 `wait()`，必须进入 SLEEPING，而不是立即得到 `-ENOTSUP`。
5. 运行中的兄弟进程退出后，父进程被唤醒并成功回收该兄弟进程。
6. 此时只剩资源受阻 ZOMBIE，`wait()` 才返回 `-ENOTSUP`。
7. 释放模拟 FD 引用后，父进程能够再次成功回收原 ZOMBIE。

测试中的 FD 指针仅用于 Host 生命周期测试，未加入生产文件层，也不表示 C 的引用计数/关闭接口已经完成。

## 3. PS / MEMINFO 系统调用边界回归

在 `tests/syscall_host_selftest.c` 增加以下检查：

- `SYS_PS` 的 capacity 为 0 时返回 0，不分配 scratch page，也不访问用户缓冲区。
- `SYS_PS` 超大 capacity 仍被限制到 `NPROC`。
- `SYS_PS` 无当前进程或当前进程无地址空间时返回 `-EINVAL`，且不分配 scratch page。
- `SYS_MEMINFO` 无当前进程或当前进程无地址空间时返回 `-EINVAL`。
- 保留原有 `copyout()` 成功及 `-EFAULT` 路径检查。

不修改 `SYS_PS=21`、`SYS_MEMINFO=20` 或 UAPI 结构布局。

## 4. Exec 状态与本轮边界

现有 B Exec 核心包括 ELF 镜像加载、argv 快照与安装、原地址空间失败回滚、原子替换进程地址空间，以及成功提交后销毁旧地址空间。本轮不重复实现这些已有功能。

后续 Ubuntu 验收应执行现有隔离模式 `MODE=exec-probe`，验证：

- 非法路径指针、缺失路径、非法 ELF 和非法 argv 的失败回滚；
- 四次连续成功镜像替换；
- PID 和内核栈保持；
- 新镜像 argv 与 BSS 初始化；
- 替换后定时器/睡眠仍正常；
- 重复 Exec 后物理页面数量稳定。

`MODE=exec-probe` 使用测试专用的嵌入式 ELF 路径适配器，不代表生产磁盘 `SYS_EXEC` 已经接通。生产模式中的 `SYS_EXEC` 仍保持 `-ENOSYS`，等待 C 文件系统路径查找/读取接口集成；本工作包不得移除该隔离。

## 5. 尚未闭环的跨成员事项

### 5.1 `procinfo_v1.user_bytes`

当前 `proc_snapshot()` 读取 `p->user_bytes`，但生产代码没有更新该字段的路径，当前值仍为 0。现有 A 公共接口没有提供进程地址空间用户映射字节数的统计接口。

本轮不使用 `mem_stats()` 的全局分配器数据冒充单进程用户内存，也不在 B 中直接遍历 A 私有页表结构。需要 A 明确提供或确认地址空间统计接口及 `user_bytes` 的精确定义，再由 B 接入。

### 5.2 C-owned 文件资源

Fork 对父进程持有 FD/cwd 的情况仍按当前契约返回 `-ENOTSUP`；Wait 不会擅自释放 C 的 FD/inode 引用；持有 C-owned 资源的孤儿 ZOMBIE 仍可能保留。待 C 提供引用复制、关闭/释放和 FD 生命周期接口后再完成集成。

## 6. 修改文件

| 文件 | 归属 | 修改内容 |
|---|---|---|
| `kernel/proc.c` | B 生产代码 | 修复 WAIT 对混合子进程集合的错误提前 `-ENOTSUP` 判断 |
| `tests/proc_fork_wait_host_selftest.c` | B 测试 | 新增资源受阻 ZOMBIE 与可运行兄弟子进程并存的回归场景 |
| `tests/syscall_host_selftest.c` | B 测试 | 补充 PS/MEMINFO 无进程、无地址空间及零容量边界检查 |
| `docs/phase3/P3_03_B08_B_ONLY_CLOSURE.md` | 文档 | 记录修复、验证边界及 A/C 未闭环事项 |
| `P3_03_B08_PATCH_MANIFEST.txt` | 文档 | 文件清单与所有权边界 |
| `P3_03_B08_APPLY_AND_ACCEPTANCE.md` | 文档 | 覆盖与 Ubuntu 验收命令 |
| `P3_03_B08_README.txt` | 文档 | 增量包说明 |

## 7. 当前验证结果

在制作包的 Host 环境执行：

```text
python3 -B -m unittest discover -s tests -p 'test_*.py' -v
Ran 51 tests
OK
```

其中包含修改后的 Fork/Wait Host 协议测试和 syscall Host 测试。

当前制作环境没有 `riscv64-unknown-elf-gcc` 和 `qemu-system-riscv64`，因此没有声称本轮已经完成 GCC 10.2.0 目标构建或 QEMU 6.2.0 生产验收。两项必须在团队 Ubuntu 22.04.5 环境按验收文档执行。

## 8. 完成判定

本工作包的源码修复和 Host 回归通过后，可认定 B 独立 WAIT 边界修复、PS/MEMINFO Host 边界回归完成。B 的 Exec 核心已有实现，但最终 RV64/QEMU Exec 专项证据仍待 Ubuntu 验收。`user_bytes` 和 C 文件资源生命周期仍属于明确的跨成员依赖，不纳入 B 独立完成声明。
