# P3-03-B02：生产用户态多进程调度与生命周期压力验证

## 1. 工作包定位

本工作包承接 P3-03-B01，在不重复实现用户态运行库、生产 INIT 启动、ELF Loader、`SYS_SBRK` 和单子进程基础检查的前提下，增加生产 `MODE=phase3` 下的多子进程端到端压力验证。

本工作包只由 B 修改用户 INIT 验收程序、B 的 INIT 退出跟踪标记和对应自动化测试；不依赖 C 当前第二阶段文件系统修复，不要求 A 修改生产代码。

基线分支：`dev-B-phase3`
基线提交：`b7598105962eabb39b1e21e12fa869506a439ca7`

## 2. 本次验证目标

B01 已在生产 INIT 中验证单个子进程的 fork 双返回、wait 状态复制失败重试、退出回收和父子堆隔离。本工作包进一步验证多个子进程同时存在时的真实用户态运行路径。

每轮创建 3 个子进程，连续执行 2 轮，总计创建并回收 6 个子进程。每轮覆盖：

1. **并发创建**：父进程连续 fork 三个子进程，在全部创建后检查进程快照。
2. **父子关系**：通过 `ps()` 确认快照包含父进程和三个子进程，子进程的 `ppid` 均指向当前父进程。
3. **时间片调度**：子进程在用户态保持 CPU 可运行状态，跨越至少 7 个系统 tick；随后通过 `ps()` 检查自身 `context_switches >= 2`。内核在 `proc_schedule_dispatch()` 将进程选为下一运行进程、切换到 `RUNNING` 时递增该计数。因此达到 2 表示该子进程至少被派发运行两次，即首次运行后又经历离开 CPU 并再次获得 CPU。结合持续跨越 7 个系统 tick 的 CPU 工作窗口及多个可运行兄弟进程，可以验证时间片抢占后的再次调度。
4. **定时睡眠与唤醒**：CPU 工作阶段结束后，三个子进程分别睡眠 2、3、4 个 tick，再退出。
5. **无序回收**：父进程不假设子进程退出顺序，通过 `wait()` 返回的 PID 匹配对应子进程，并核对唯一退出状态。
6. **无遗留子进程**：三个子进程全部回收后，额外 `wait(0)` 必须返回 `-ECHILD`，`ps()` 必须只剩父进程。
7. **地址空间隔离**：每个子进程修改自己的堆槽位，父进程在全部子进程回收后仍必须读到原值。
8. **回收后的再次创建与 PID 单调性**：第二轮继续创建三个子进程，并要求新 PID 大于上一轮最后一个 PID，验证进程回收后仍可继续创建新进程。本测试不单独断言具体 PCB 槽位是否被复用。

## 3. 实现说明

### 3.1 `user/init.c`

新增 `run_process_batch()`，每轮执行三个子进程的生产生命周期测试。子进程先验证自身 PID 和继承的堆内容，再以 `uptime()` 观察至少七个 tick 的运行窗口，在循环中执行 volatile 运算，随后执行差异化定时睡眠，写入私有堆副本并以轮次/子进程序号编码的状态退出。

父进程记录三个 PID，使用 `ps()` 验证进程快照和父子关系；之后按实际 `wait()` 返回顺序匹配 PID，检查状态唯一且正确。每轮完成后验证 `ECHILD`、堆隔离和进程快照归一。

两轮测试分别使用不同退出状态范围。失败时 INIT 返回非 7 状态：第一轮使用 `41–54`，第二轮使用 `61–74`（具体值为 `40/60 + run_process_batch()` 返回码）。原有成功退出状态 7 保持不变。

### 3.2 `kernel/init.c`

保留原有 P3-02 标记和 B01 标记。只有原始 INIT 进程以状态 7 退出时，才额外输出：

```text
P3-03-B02: multi-process scheduling stress PASS
```

若 INIT 以其他状态退出，则输出 B02 FAIL 标记。状态 7 只有在 B01 检查和两轮 B02 检查全部完成后才会返回。

### 3.3 自动化测试

`tests/test_user_syscall_runtime.py` 新增源代码契约检查，确认生产 INIT 包含三子进程、两轮运行、CPU tick 窗口、定时睡眠、父子 PID 快照、无序 wait、ECHILD、PID 单调性和 B02 PASS/FAIL 标记。

现有 `test_proc_fork_wait_host.py` 已覆盖 Host 侧多兄弟进程、重复 fork/exit/wait、PID 递增、阻塞 wait、孤儿回收等协议；本工作包不复制或替代这些测试，而是补充真实生产用户态路径的 QEMU 验收。

## 4. 修改范围与边界

| 文件 | 责任 | 改动 |
|---|---|---|
| `user/init.c` | B | 增加两轮三子进程生产压力测试 |
| `kernel/init.c` | B | 保留 P3-02/B01 标记并增加 B02 标记 |
| `tests/test_user_syscall_runtime.py` | B | 增加 B02 源码契约测试 |
| `docs/phase3/P3_03_B02_MULTI_PROCESS_STRESS.md` | B | 本工作包说明 |
| `P3_03_B02_PATCH_MANIFEST.txt` | B | 文件清单与验证边界 |
| `P3_03_B02_APPLY_AND_ACCEPTANCE.md` | B | 覆盖及 Ubuntu 验收步骤 |

不修改：
- A 的 `arch/`、Trap、Timer、页表、`mm/aspace.c`、`mm/uaccess.c` 和 VirtIO 生产代码。
- C 的 `fs.c`、`fs.h`、inode/file、磁盘格式和 Buffer Cache 生产代码。
- 冻结的 UAPI syscall 编号、结构布局和错误码。
- `proc_fork()`、`proc_wait()`、调度器和时间片生产实现；本工作包验证现有实现，不擅自重写。
- 生产磁盘 `SYS_EXEC`、FD/cwd、PIPE、Shell 和 indirect block。

## 5. 当前开发环境验证

在本工作包生成环境中已完成：

- `test_user_syscall_runtime.py`：9/9 PASS。
- 全量 Python 自动化测试：48/48 PASS，unittest 汇总为 `OK`。
- 使用 Clang RISC-V target 编译修改后的 `user/init.c`、`user/syscall.c`：通过。
- 使用 Clang/LLD 链接 INIT ELF：通过。
- `tools/check_user_elf.py`：通过，识别为 ELF64、little-endian、RISC-V、ET_EXEC，入口 `0x1000`，两个 LOAD 段。
- 使用 Clang RISC-V target 编译修改后的 `kernel/init.c`：通过。

以上是本工作包生成环境中的独立验证，不作为团队指定 GCC/QEMU 端到端验收证据。本生成环境没有 `riscv64-unknown-elf-gcc` 和 `qemu-system-riscv64`，因此无法在该环境完成团队统一环境验收。

不得将本地 Clang 编译或 Host 自动化测试表述为 RV64/QEMU 端到端验收通过。

## 6. Ubuntu 22.04.5 实际验收结果

本工作包已在团队统一 Ubuntu 22.04.5 环境完成实际验收。

### 6.1 编译环境

- GCC：10.2.0。
- QEMU：6.2.0。
- 分支：dev-B-phase3。

### 6.2 强制生产构建

执行 make -B MODE=phase3。

结果：PASS。

INIT ELF 和 Kernel ELF 均成功重新构建。

### 6.3 ELF 检查

- INIT：ELF64、RISC-V、ET_EXEC，入口地址 0x1000。
- Kernel：ELF64、RISC-V、ET_EXEC，入口地址 0x80200000。

结果：PASS。

### 6.4 QEMU 生产运行

执行 make MODE=phase3 run。

结果：PASS。

原始串口日志：
build/phase3/p3-03-b02-cleanup-acceptance.log

成功出现：

- Init: embedded ELF published
- H2: starting scheduler
- Init: user exit status 7
- P3-02: init exit status=7; user syscall probe PASS
- P3-03-B01: user process runtime PASS
- P3-03-B02: multi-process scheduling stress PASS

### 6.5 自动化测试

全量 Python 自动化测试：

- 测试数量：48。
- 通过数量：48。
- 失败数量：0。
- 最终结果：OK。

结果：PASS。

### 6.6 最终验收结论

P3-03-B02 的两轮三子进程压力测试已经通过实际生产环境验收。

GCC 生产构建、ELF 检查、QEMU 生产运行和全量 Python 自动化测试全部通过。

本次验收仅证明内嵌 INIT 的多进程调度与生命周期路径通过，不代表磁盘文件系统、生产磁盘 SYS_EXEC、FD/cwd 或 ABC 文件系统联调完成。
