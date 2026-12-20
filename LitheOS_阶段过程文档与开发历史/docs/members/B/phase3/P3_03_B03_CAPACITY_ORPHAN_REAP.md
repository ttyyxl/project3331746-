# P3-03-B03：生产进程表容量与孤儿进程自动回收验证

## 1. 工作包定位

本工作包属于成员 B 第三阶段独立工作，基于 `dev-B-phase3` 当前已完成的 P3-03-B01、P3-03-B02，补充真实生产 U-mode 路径尚未覆盖的两个边界：

1. 进程表达到 `NPROC=32` 时，Fork 必须以 `-EAGAIN` 失败；Wait 回收后必须恢复创建能力。
2. 中间父进程退出时，其仍存活的子进程必须脱离原父进程；孤儿进程退出后必须自动释放 PCB，不能永久占用进程表。

本工作包只修改 B 负责的生产 INIT 验收代码、B 的退出标记和 B 的源码契约测试。不修改 A 的架构生产代码，不实现 C 的文件/目录资源接口。

基线：`dev-B-phase3`，`789ba902b3454f4431edfc4e05f8d263df2cd271`。

## 2. 当前审查结论与范围依据

当前生产实现已经具备：

- `NPROC=32` 固定进程表。
- `proc_reserve_slot()` 在无 UNUSED 槽位时返回 `-EAGAIN`。
- `proc_wait()` 回收 ZOMBIE PCB，并在无子进程时返回 `-ECHILD`。
- `proc_exit()` 将退出进程的子进程设置为无父进程并标记 `orphan_reap`。
- `proc_scheduler_reap_exited()` 在安全离栈后释放退出进程的执行资源，并自动回收已标记且无 C-owned 资源的孤儿 ZOMBIE。

此前 Host 测试已覆盖容量、失败回滚、重复创建回收及孤儿清理协议。本工作包补充真实生产 INIT/QEMU 路径，避免仅凭模拟上下文切换测试推断端到端行为。

## 3. 实现内容

### 3.1 生产进程表容量测试

`user/init.c` 新增 `run_process_capacity_probe()`：

1. 保留初始 INIT 作为一个进程，连续 Fork 31 个子进程，填满 32 个 PCB 槽位。
2. 子进程在首次获得 CPU 后立即以独立状态码退出。测试在发起溢出 Fork 前不等待每个子进程都完成退出，因此容量断言针对的是 31 个尚未被 `wait()` 回收的子进程条目；这些条目无论处于 RUNNABLE、RUNNING 还是 ZOMBIE 状态，都会继续占用 PCB 槽位。对于已经退出的子进程，其 ZOMBIE PCB 仍须等待父进程 `wait()` 后才能释放。
3. 使用 `ps()` 检查快照恰有 32 项，校验每项版本、父 PID、子 PID 唯一性。
4. 再次 Fork 必须返回 `-EAGAIN`。
5. 通过 wait-any 回收全部 31 个子进程，并按返回 PID 核对对应退出状态，不假定退出顺序。
6. 再次 Wait 必须返回 `-ECHILD`，进程快照恢复为仅有 INIT。
7. 再创建并回收一个子进程，验证 PCB 容量恢复且 PID 继续单调递增。

如果中途检查失败，清理辅助函数仍按 PID 跟踪并 Wait 尚未回收的子进程，避免测试失败留下活动子进程。

### 3.2 生产孤儿进程回收测试

`user/init.c` 新增 `run_orphan_reap_probe()`，构造三级进程关系：

`INIT -> child -> grandchild`

1. INIT Fork child。
2. child Fork grandchild。
3. grandchild 进入定时睡眠，随后退出。
4. child 不等待 grandchild，直接退出。
5. INIT Wait 回收 child。
6. INIT 使用 `ps()` 确认 grandchild 仍存在，但 `ppid=0`，证明 child 退出时已将其变为孤儿。
7. INIT 睡眠至 grandchild 的更早期限之后，再次检查进程快照。
8. 快照必须只剩 INIT，证明孤儿退出后由调度器自动回收 PCB。

本测试不伪造共享内存、父子通知或 C 文件资源；只使用现有 Fork、Wait、Sleep、PS 系统调用。

### 3.3 验收标记

保留原有 P3-02、B01、B02 标记，新增：

`P3-03-B03: process capacity and orphan reaping PASS`

若 INIT 未以约定状态 7 退出，则同时输出 B03 FAIL 标记。

## 4. 修改文件与边界

| 文件 | 责任 | 改动 |
|---|---|---|
| `user/init.c` | B | 增加进程表容量、`-EAGAIN`、回收恢复及孤儿自动回收生产测试 |
| `kernel/init.c` | B | 增加 B03 PASS/FAIL 标记 |
| `kernel/proc.c` | B | 修正 A 架构符号依赖注释；不改进程管理逻辑 |
| `include/kernel/proc.h` | B | 修正已过时的注释，反映生产进程生命周期与架构切换已集成 |
| `tests/test_user_syscall_runtime.py` | B | 增加容量与孤儿路径源码契约检查 |
| `docs/phase3/P3_03_B03_CAPACITY_ORPHAN_REAP.md` | B | 工作包说明 |
| `P3_03_B03_PATCH_MANIFEST.txt` | B | 文件与验证边界清单 |
| `P3_03_B03_APPLY_AND_ACCEPTANCE.md` | B | 覆盖与 Ubuntu 验收步骤 |

不修改：
- A 的 `arch/`、`mm/aspace.c`、`mm/uaccess.c`、Timer、Trap、trampoline、上下文切换和页分配生产代码。
- C 的文件系统、inode/file、FD/cwd、磁盘格式和 Buffer Cache。
- `kernel/proc.c` 的进程管理逻辑、`kernel/runqueue.c`、`kernel/syscall.c` 的生产实现；`kernel/proc.c` 仅有 A 架构符号依赖注释修正。
- 冻结的 UAPI syscall 编号、结构布局和错误码。
- 生产磁盘 `SYS_EXEC`、Pipe、Shell 和重定向。

## 5. A/B 接口审查结果

当前源码中，B 本工作包所依赖的 A 接口均已在生产分支中提供：

- `arch_context_switch()`：`include/kernel/arch.h` 声明，`arch/riscv/context_switch.S` 导出。
- `arch_user_return()`、`arch_enter_user()`：`include/kernel/arch.h` 声明，`arch/riscv/user_return.c` 实现。
- 用户 Trap：`arch/riscv/user_trap_entry.S`、`arch/riscv/proc_user_trap.c`。
- Timer：`arch_timer_init()`、`arch_timer_rearm()` 及内核/用户定时器分发已进入 `MODE=phase3`。
- 地址空间：`as_clone()`、`as_destroy()`、`as_trapframe()`、`as_satp()` 已由 `mm/aspace.c` 实现。
- 用户复制：`copyout()` 已由 `mm/uaccess.c` 实现。
- 生产 `MODE=phase3` 已链接上述 A 生产文件。

用户态定时器路径按约定先由 A `arch_timer_rearm()`，再调用一次 B `proc_user_timer_return()`。当前审查没有发现需要 A 为 B03 新增接口或修改 A 生产代码的阻塞项。

后续若 Ubuntu/QEMU 验收出现架构级故障，应按原有职责边界向 A 提交可复现日志和具体接口问题，不由 B 直接改写 A 生产代码。

## 6. 本工作包生成环境预验证

已在生成环境完成：

- `test_user_syscall_runtime.py`：11/11 PASS。
- `test_proc_fork_wait_host.py`：1/1 PASS。
- `test_proc_exit_host.py`：1/1 PASS。
- 使用 Clang RISC-V target 编译 `user/init.c`、`kernel/init.c`、`kernel/proc.c`：通过。
- 使用 Clang/LLD 链接生产 INIT ELF：通过。
- `tools/check_user_elf.py`：通过，ELF64 little-endian RISC-V ET_EXEC，入口 `0x1000`，两个 LOAD 段。
- `-fstack-usage` 检查：容量测试函数静态栈帧 2112 字节，`main` 为 288 字节；均在现有四页用户栈范围内。

以上属于包生成环境的 Host/Clang 预验证，不等同于团队指定 GCC/QEMU 端到端验收。当前生成环境没有团队 Ubuntu 虚拟机的 GCC 10.2.0 和 QEMU 6.2.0。

## 7. 验收边界

本工作包旨在用团队统一 Ubuntu 22.04.5、GCC 10.2.0、QEMU 6.2.0 对真实生产 INIT 执行端到端验证。生成包中的源码契约测试和 Clang 编译不能替代该验收。

只有在以下条件全部满足后，才可标记 B03 完成：

- 全量 Python unittest 最终结果为 `OK`。
- `make -B MODE=phase3` 使用 GCC 10.2.0 强制重建成功。
- INIT 与 Kernel 均为 ELF64 RISC-V ET_EXEC。
- QEMU 串口出现 P3-02、B01、B02、B03 全部 PASS 标记。
- 不出现 B03 FAIL、PANIC、用户异常或 unexpected exit。
- 保留完整构建、测试、ELF 和 QEMU 原始日志。

本工作包不代表磁盘文件系统、生产磁盘 SYS_EXEC、非空 FD/cwd 或 ABC 文件系统联调完成。
