# B 第二阶段 P2-01：独立就绪队列与 RR 选择策略

日期：2026-12-10
范围：B-owned P2-01；不包含架构上下文切换、定时器抢占或用户态运行。

## 1. 本次目标

在不依赖 A 的架构接口、A 的内存管理实现或 C 的文件系统接口的前提下，为 B 的后续调度器提供一个固定容量 FIFO 就绪队列。

本模块是调度策略/数据结构，不是完整调度器。它不执行上下文切换，不启用中断，不改变当前进程，不创建或销毁进程，也不把 EMBRYO 自动发布为 RUNNABLE。

## 2. 实际新增文件

- `include/kernel/runqueue.h`：B 内部就绪队列类型和接口。
- `kernel/runqueue.c`：固定容量 NPROC 的环形 FIFO 队列实现。
- `tests/runqueue_host_selftest.c`：真实 C 模块的宿主自测。
- `tests/test_runqueue_host.py`：自动编译并运行宿主自测。
- `tests/kernel_selftest.c`：增加真实目标侧 FIFO/RR、满队列和环形回绕自测。
- `tests/Makefile`：将 `kernel/runqueue.c` 纳入 B 目标自测链接。
- `tools/b_acceptance.py`：修正验收摘要范围，明确包含 P2-01 队列策略且不代表完整调度器。
- `B_PHASE2_P2_01_RUNQUEUE.md`：本说明及验收边界。

没有修改 `proc.h`、`proc.c`、`sync.c`、syscall ABI、PCB 字段、trapframe/context 布局或 A/C 文件。

## 3. 数据结构和语义

- 容量固定为 `NPROC`，不动态分配内存。
- FIFO 环形缓冲区；push 加入队尾，pop 选择队首。
- 只接受 `pid > 0` 且状态为 `RUNNABLE` 的进程。
- 同一进程指针或同一 PID 不允许重复入队。
- 每个队列项保存 PID 快照；进程槽位被回收并复用、但旧队列项未移除时，校验会检测到 PID 不匹配。
- remove 支持从队首、中间或队尾移除，保持剩余 FIFO 顺序。
- 每个公开操作先检查队列内部不变量；损坏时返回 `-ECORRUPT`。
- 队列不内部加锁。所有操作及相应 PCB 状态变化必须由未来调度器使用同一把调度锁串行化。

## 4. 调用约定

调度器在持有调度锁时执行：

1. 新进程完成构造后，先将状态置为 `RUNNABLE`，再 `runqueue_push()`。
2. 选择下一个进程时 `runqueue_pop()`；仍在同一临界区内将其状态改为 `RUNNING`。
3. 当前进程 yield 或时间片到期时，先按状态规则改为 `RUNNABLE`，再 `runqueue_push()` 到队尾。
4. 进程转为 `SLEEPING` 或 `ZOMBIE`、或被回收前，必须先 `runqueue_remove()`（若已入队）。
5. `runqueue_pop()` 不改变进程状态；调用者必须在同一锁保护下完成状态转换。

进程指针必须指向有效的 B PCB 槽位，且其生命周期必须覆盖队列成员期。PID 快照用于检测槽位复用，不替代生命周期管理。

## 5. 接口

- `runqueue_init(rq)`：初始化未发布队列。
- `runqueue_push(rq, p)`：追加 RUNNABLE 进程。
- `runqueue_pop(rq, &p)`：取出最早进程；空队列返回 `-EAGAIN`。
- `runqueue_remove(rq, p)`：按指针移除；不存在返回 `-ENOENT`。
- `runqueue_count(rq, &count)`：校验后读取数量。
- `runqueue_contains(rq, p, &found)`：校验后检查成员。
- `runqueue_validate(rq)`：完整检查环形队列、状态、PID 快照和重复项。

## 6. 测试

执行：

```bash
python3 -B -m unittest discover -s tests -p 'test_runqueue_host.py' -v
python3 -B -m unittest discover -s tests -p 'test_*.py' -v

# Ubuntu：使用全新证据目录进行目标侧集成验收（需要既有 A 快照和工具链）
python3 -B tools/b_acceptance.py \
  --target \
  --a-root build/a-cbc45c5-v01-02 \
  --m-root build/a-30d2ce9-v01-01 \
  --out build/b-phase2-p2-01-acceptance-20261210-01
```

C 语言自测使用宿主编译器 `-std=c11 -Wall -Wextra -Werror -O2` 编译真实 `kernel/runqueue.c`，不使用 A/C 替身。

覆盖：
- 空队列、NULL 参数及空 pop；
- 单进程 push/pop；
- RUNNING 进程拒绝入队；
- 重复指针和 PID 拒绝；
- 三进程多轮 FIFO/RR 顺序；
- 队首/中间/队尾移除，以及环形回绕后的队列移除；
- 满队列、环形缓冲区回绕；
- PCB 状态变化和 PID 变化导致的陈旧成员检测；
- head/count 越界及非活动槽位残留检测。

## 7. 本次代码环境中的实际验证

在本次隔离工作副本中已执行：

| 验证 | 结果 | 边界 |
|---|---|---|
| 新增 runqueue Host 自测 | PASS | 真实 `kernel/runqueue.c`，GCC/宿主编译器，`-Wall -Wextra -Werror` |
| 全部 Python/C Host 测试 | 23/23 PASS | 包含既有 22 项及新增 runqueue 测试 |
| AddressSanitizer + UndefinedBehaviorSanitizer | PASS | 对 runqueue 自测执行，无报告 |
| RV64 目标对象编译 | PASS | Clang `--target=riscv64-unknown-elf`、`rv64ima/lp64`，仅编译 `kernel/runqueue.c` |
| RV64 未定义符号检查 | NONE | runqueue 目标对象没有未解析外部符号 |
| RV64 kernel selftest 编译 | PASS | Clang 目标编译，使用测试头文件完成语法/目标对象编译检查 |
| Ubuntu GCC 10.2/QEMU 6.2 目标验收 | NOT_RUN | 需用户在 Ubuntu 使用真实工具链和 A 快照复测 |

本次工作环境没有项目 `.git` 目录、A 的 build 快照，也没有 `riscv64-unknown-elf-gcc` 或 QEMU。因此没有声称完成 GCC 10.2 构建、真实 QEMU 启动或 A/B 目标集成。

## 8. 明确未完成

本次没有实现或验收：
- `proc_yield()` 与真实 context switch；
- `proc_tick()` 的时间片到期抢占；
- `arch_context_switch()`、`arch_user_return()` 或定时器底层；
- RUNNING/current 发布和完整状态机；
- sleep/wakeup、mutex；
- fork/exec/wait/exit；
- U-mode 运行、ecall/trap 返回链；
- C 文件系统和 FD 资源操作；
- RV64/QEMU 目标构建或集成。

这些不能由本次 FIFO/RR 队列 Host PASS 推导为已完成。目标侧自测代码已加入现有 B QEMU 验收入口，但尚未在用户的 Ubuntu 工具链上执行。后续须由 B 将队列集成到进程表锁保护下，并在 A 提供架构切换接口后完成真实目标验收。
