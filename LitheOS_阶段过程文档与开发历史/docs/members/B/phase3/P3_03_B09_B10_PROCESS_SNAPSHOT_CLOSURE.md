# P3-03-B09/B10：SYS_PS 进程快照字段闭环与 B 独立阶段收口

## 1. 工作包定位

B01、B02、B03 已在真实用户态 INIT 中覆盖堆、Fork/Wait、多进程调度、定时睡眠、进程表容量和孤儿进程回收；B07 接通了 `SYS_MEMINFO`；B08 修复了 Wait 在“一个子进程受 C 资源阻塞、另一个子进程仍存活”场景下过早返回的问题，并补充 WAIT / PS / MEMINFO Host 边界测试。

本包将 B 能独立完成的剩余进程快照字段检查集中收口，不再新增系统调用编号或改变 ABI。

## 2. B09：生产 SYS_PS 字段验证

### 2.1 验证字段

生产 INIT 现在检查：

| 字段 | 验证方式 | 所属边界 |
|---|---|---|
| `version` | 必须等于 `UAPI_VERSION` | 冻结 UAPI |
| `pid` | 必须为正数，并与当前进程或已知子进程匹配 | B |
| `ppid` | INIT 为 0；普通子进程为 INIT PID；孤儿为 0 | B |
| `state` | 当前 INIT 必须为 RUNNING；已发布子进程必须处于 RUNNABLE 至 ZOMBIE 范围 | B |
| `name` | INIT 和 Fork 子进程均应为 `init`，并且完整 NUL 终止 | B |
| `user_ticks` | 子进程执行 CPU 压力测试后必须有用户态 tick 记录 | B |
| `context_switches` | INIT 至少被调度一次；压力子进程至少被再次派发 | B |
| `user_bytes` | 不解释、不伪造实际数值 | 依赖 A 的地址空间统计接口 |

V1 `procinfo_v1.state` 继续使用既有 B 进程状态映射：RUNNABLE=2、RUNNING=3、SLEEPING=4、ZOMBIE=5。本包没有修改 `enum proc_state`、UAPI 结构或编号。

### 2.2 生产覆盖路径

新增检查覆盖：

1. 多子进程批次中的父进程和子进程快照；
2. 子进程在 CPU 压力运行后对自身 `user_ticks` 与 `context_switches` 的检查；
3. 进程表容量测试中的父子进程记录；
4. 孤儿进程的 PPID、名称和状态；
5. 全部子进程回收后的 INIT 单进程快照。

这些检查均通过既有 `ps()` 用户态封装和生产 `SYS_PS` 路径执行。

## 3. B09：真实 proc_snapshot Host 回归

新增 `tests/proc_snapshot_host_selftest.c` 和 `tests/test_proc_snapshot_host.py`。

测试脚本编译当前工作区的真实：

- `kernel/proc.c`
- `kernel/runqueue.c`

仅使用已有 Host 支持替代页分配、地址空间和架构切换依赖，不替换 `proc_snapshot()`。

覆盖：

- 进程记录字段映射；
- 父子 PID/PPID 关系；
- 进程状态映射；
- 用户 tick、上下文切换计数和 `user_bytes` 字段的原样复制；
- 进程名称和 NUL 终止；
- 快照输出记录零初始化；
- 零容量、单记录容量和超大容量；
- 进程释放后快照不再包含该进程；
- 内核栈分配与释放平衡。

该 Host 测试验证快照序列化，不模拟真实 RV64 调度、用户态陷入或 A 的地址空间统计。

## 4. B10：生产 INIT 聚合闭环标记

`kernel/init.c` 保留既有 P3-02、B01、B02、B03、B07 标记，新增：

```text
P3-03-B09: process snapshot accounting PASS
P3-03-B10: B-owned production runtime closure PASS
```

失败路径输出对应 FAIL。

B10 仅表示 B 所负责的生产 INIT 用户态运行路径中，本包纳入的 B 检查全部通过；不表示 A/B/C 全部集成完成，也不表示生产磁盘 Exec 或文件系统已完成。

## 5. 文件与修改边界

本包修改既有文件：

- `kernel/init.c`
- `user/init.c`
- `tests/test_user_syscall_runtime.py`

新增：

- `tests/proc_snapshot_host_selftest.c`
- `tests/test_proc_snapshot_host.py`
- 本工作包文档和清单。

本包不修改：

- B08 已提交的 `kernel/proc.c`、WAIT 回归测试；
- A 的 `arch/`、`mm/`、Trap、页表、地址空间生产实现；
- C 的文件系统、inode/file、FD/cwd、磁盘和事务实现；
- 冻结 UAPI syscall 编号及结构布局。

## 6. 未完成的跨成员依赖

1. `procinfo_v1.user_bytes` 的实际数值需要 A 提供地址空间统计接口。B 目前只能保留并复制字段，不能从 opaque `struct aspace` 推断真实用户内存占用。
2. Fork 的 cwd/FD 引用复制、Wait/Exit 的 C 文件资源最终释放及孤儿文件资源回收需要 C 提供对象引用接口。
3. 生产磁盘 `SYS_EXEC` 需要 C 提供路径查找与文件读取接口；独立 `exec-probe` 不能替代该生产路径。
4. `SYS_FSSTAT` 需要 C 的文件系统统计接口。

以上依赖不计入本包的 B 独立工作缺陷。

## 7. 最终验收

在团队 Ubuntu 22.04.5、GCC 10.2.0、QEMU 6.2.0 环境中：

- 新增 proc_snapshot Host 测试通过；
- 用户态 syscall/runtime 契约测试通过；
- 全量 Python 测试通过；
- `make -B MODE=phase3` 成功；
- INIT 与 Kernel ELF 均为 ELF64 / RISC-V；
- QEMU 生产模式输出 P3-02、B01、B02、B03、B07、B09、B10 全部 PASS；
- 串口无 PANIC、FAIL、unexpected 或 fault。

实际验收结果必须以用户在 Ubuntu 中执行生成的原始日志为准。
