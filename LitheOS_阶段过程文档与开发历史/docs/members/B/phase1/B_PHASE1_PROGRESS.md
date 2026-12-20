# LitheOS 成员 B：第一阶段（D1–D2 / v0.1）验收与交付摘要

日期：2026-12-10
成员：B
仓库：`https://github.com/ttyyxl/project3331746-.git`
分支：`dev-B`
验收基线：`13dfb515e5f48c2415b88984ad35a8d7f668f0c4`
验收证据：`build/b-phase1-acceptance-20261210-02/`

## 1. 阶段范围

依据《OS原理赛道_三人15天优化分工 V2.0》第六节，B 在 D1–D2 的交付为：

- D1：测试启动器、PCB/ABI 草案、用户程序编译骨架。
- D2：调度与进程骨架、syscall stub。
- D2 团队验收：v0.1 基础设施可运行，三人均有可验证产出。

本文件只记录 B
第一阶段。这里的“进程/调度骨架”不等于完整调度器已完成；真实上下文切换、RR
抢占、完整进程生命周期和 U-mode 运行仍属于后续工作。

## 2. B 模块交付与对应测试

| 模块             | 实际交付                                                                                                                                           | 本轮验证                                                               | 结论与边界                                                                   |
|------------------|----------------------------------------------------------------------------------------------------------------------------------------------------|------------------------------------------------------------------------|------------------------------------------------------------------------------|
| 测试启动器       | `tests/runner.py`、`tests/run_b_target_cases.py`、`tools/b_acceptance.py`；串口捕获、超时、panic/成功标记判定、失败停止、结果汇总及输出目录保护    | `test_boot_runner.py` 包含在 22 项宿主测试中；统一验收流程实际执行     | 已实现、已验证；目标 case 的结果见 `target-results/`                         |
| PCB / ABI        | `include/kernel/proc.h`、`include/kernel/sync.h`、`include/kernel/syscall.h`、`include/uapi/`；PCB、trapframe、context、syscall 号和 UAPI 布局断言 | `test_abi_compile.py`；公开头文件编译与布局检查                        | 已实现、已验证；`sizeof(trapframe)=288`、`sizeof(context)=112`               |
| 用户程序编译骨架 | `user/crt0.S`、`user/init.c`、`user/user.ld`、`user/Makefile`、`tools/check_user_elf.py`                                                           | 用户 ELF `check / inspect / embed`                                     | 已构建、已检查、已嵌入；`u_mode_execution=NOT_RUN`，不代表已进入 U-mode 运行 |
| 进程骨架         | 静态 PCB 表、状态、PID、EMBRYO 预留/释放、内核栈所有权、aspace/TF 成对绑定与构造回滚、访问器、快照、启动 tick 计数                                 | `test_proc_aspace_host.py`；内核目标 case 0；内核栈 host/RV64 专项测试 | v0.1 基础骨架已实现并验证；没有完整调度、上下文切换、fork/exec/wait/exit     |
| syscall stub     | `kernel/syscall.c` 基础分派；`a7` 取号、`a0` 返回；GETPID、UPTIME；未实现调用和未知号返回 `-ENOSYS`；EXIT 为明确的未实现诊断                       | `test_syscall_host.py`；内核目标 case 0 和 case 3                      | 基础分派已实现并验证；不代表真实 U-mode ecall 链路已接通                     |
| 同步基础         | `kernel/sync.c` 单 hart 自旋锁、嵌套 IRQ 状态保存/恢复、acquire/release 顺序和非法操作诊断                                                         | `test_sync_host.py`；内核 RV64/QEMU case 0、1、2、4、5                 | 自旋锁基础已实现并验证；可睡眠 mutex 未实现                                  |

## 3. 本次 Ubuntu 统一验收

实际执行命令：

``` bash
python3 -B tools/b_acceptance.py \
  --target \
  --a-root build/a-cbc45c5-v01-02 \
  --m-root build/a-30d2ce9-v01-01 \
  --out build/b-phase1-acceptance-20261210-02
```

`summary.json` 的真实汇总：

| 验收项                       | 实际结果             |
|------------------------------|----------------------|
| `host_status`                | PASS                 |
| `target_status`              | PASS                 |
| `overall_status`             | PASS                 |
| Host Python 测试             | 22/22 PASS           |
| 内核栈 Host 测试             | 4/4 PASS             |
| 内核栈 RV64/QEMU             | 4/4 PASS             |
| 进程/同步/syscall RV64/QEMU  | 6/6 PASS             |
| A 启动源码快照检查           | PASS，8 个源文件匹配 |
| A 内存分配器快照检查         | PASS，2 个源文件匹配 |
| 用户 ELF check/inspect/embed | PASS                 |

### 3.1 宿主测试明细

`host-python-tests.log` 中 22 项全部通过：

- 启动器：成功标记、原始日志、分段标记、panic
  优先级、超时、环境错误、失败停止、已有输出目录保护等。
- ABI：公开头文件编译及结构布局检查。
- 进程地址空间绑定：所有权、匹配的
  aspace/trapframe、重复绑定拒绝、失败回滚。
- 同步：真实 `kernel/sync.c` 的嵌套 IRQ 语义和非法操作诊断。
- syscall：返回值、寄存器保留和 EXIT 诊断路径。
- ELF 检查器：动态段、入口权限、截断文件、未定义符号、W+X、机器类型和
  ABI 等样本。

内核栈 Host 专项 `case0–case3` 全部 PASS。

### 3.2 内核栈 RV64/QEMU 专项

`kstack-rv64/summary.json`：四组全部 PASS。

构建实际链接：

- B：`kernel/proc.c`、`kernel/sync.c`、`tests/proc_kstack_selftest.c`。
- A：快照中的 `mm/page.c`、启动/IRQ/UART/panic 文件及链接脚本。

`commands.json` 证明该专项不链接
`kernel/syscall.c`，不链接宿主测试支持文件；使用真实 A 页分配器和 B
自旋锁。`source-manifest.json` 记录 A 10 个文件、B 7 个文件的
SHA256。四组 `nm -u` 输出为空，四份串口日志、构建日志和反汇编均保存。

### 3.3 进程/同步/syscall RV64/QEMU

`target-results/summary.json`：六组全部通过。

| Case | 实际场景                                        | 判定 |
|------|-------------------------------------------------|------|
| 0    | 正常启动、自旋锁/进程预留/快照/syscall 基础自测 | PASS |
| 1    | 递归获取自旋锁，触发预期诊断                    | PASS |
| 2    | 未持有锁时解锁，触发预期诊断                    | PASS |
| 3    | v0.1 进程退出尚未实现，触发预期诊断             | PASS |
| 4    | 临界区内 SIE 被错误开启，触发预期诊断           | PASS |
| 5    | 持锁时 SIE 被错误开启后解锁，触发预期诊断       | PASS |

case 0 的 acquire/release 反汇编顺序检查均为 PASS。预期 PANIC case 的
PASS 表示精确诊断被触发，不表示相应 v0.2 功能已经实现。

### 3.4 用户 ELF

`user-elf-check-inspect-embed.log` 显示：

- ELF64、RISC-V、小端、静态 ET_EXEC。
- 入口地址 `0x1000`，两个 LOAD 段。
- ELF 检查、readelf 检查和嵌入对象生成均成功。
- `u_mode_execution=NOT_RUN`。

因此本阶段证明的是用户 ELF
构建骨架可用，不是内核已成功加载并运行用户程序。

## 4. A/C 依赖与协作边界

- B 的独立目标验收使用 A 的精确源码快照：启动相关 8 个文件，以及
  `30d2ce9` 中的 `mm/page.c` 和 `mm.h`。快照核对全部 PASS；本轮没有合并
  A 分支。
- A 已在协作消息中报告 `e8af4bf` 提供公开 `as_trapframe()`，并报告 A/B
  真实 RV64/QEMU 隔离联调通过。该联调报告不等同于本次 B acceptance
  的独立复测；本次 B 目标 selftest 的地址空间 getter/destructor
  边界使用测试替身。
- D1–D2 的 B 工作没有必须等待 C 提供的代码接口；文件系统、FD
  后端和事务恢复不属于本阶段 B 的前置条件。

## 5. 第一阶段结论与未纳入范围

**B 的 D1–D2 / v0.1 基础设施交付及本轮模块隔离验收通过。** 这不是完整
LitheOS 团队统一构建验收，也不是完整用户态运行验收。

明确未完成、不得写成 PASS 的功能：

- 真实上下文切换、RR 抢占调度和可运行进程。
- fork/exec/wait/exit、僵尸回收及完整失败清理。
- U-mode 程序实际执行及完整 ecall/trap 返回链。
- sleep/wakeup、可睡眠 mutex。
- Shell、FD、pipe、dup、重定向。
- 文件系统和事务恢复联调。

这些按原分工进入后续阶段，不作为本轮缺陷隐藏，也不在本轮越界实现。

## 6. Git 基线与本次提交范围

验收时 Git 基线：

- 分支：`dev-B`
- HEAD：`13dfb515e5f48c2415b88984ad35a8d7f668f0c4`
- `origin/dev-B` 的本地跟踪记录与 HEAD 对齐。
- 暂存区为空；工作区存在 B
  第一阶段未提交源码/测试以及其他草稿/异常命名文件。

本次只应提交经审查的 B 第一阶段源码、测试和本文件/模块验收文档。严禁
`git add .`。以下不应混入：`B_V01_*_DRAFT.md`、依赖审查/操作说明草稿、`PATCH_MANIFEST.json`、`README_APPLY.txt`、异常命名的
`pace_test.c...` 文件，以及任何 A/C 生产源码或其他工作包修改。

提交前须在 Ubuntu 再检查
`git status`、`git diff`、暂存区和远程状态。远程状态不能核实则停止，不
force push。

## 7. 证据位置

所有本轮原始证据保存在：

`build/b-phase1-acceptance-20261210-02/`

重点文件：

| 证据             | 路径                                                                                 |
|------------------|--------------------------------------------------------------------------------------|
| 总结和环境       | `summary.json`、`environment.json`                                                   |
| 22 项宿主测试    | `host-python-tests.log`                                                              |
| 内核栈 Host      | `kstack-host-tests.log`、`kstack-host/summary.json`                                  |
| A 启动快照       | `check-a-boot-snapshot.log`                                                          |
| A 内存快照       | `check-a-memory-snapshot.log`                                                        |
| 内核栈 RV64/QEMU | `kstack-rv64/summary.json`、`kstack-rv64/commands.json`、`kstack-rv64/case*-run.log` |
| 六组内核目标测试 | `target-results/summary.json`、`target-results/case-*/serial.log`                    |
| 反汇编与原子顺序 | `target-results/case-0/objdump.log`、`target-results/case-0/atomic-order.json`       |
| 用户 ELF         | `user-elf-check-inspect-embed.log`、`user-build/`                                    |

本目录含 135
个文件及相关子目录；没有发现独立截图文件，验收依据为原始命令日志、结果
JSON、ELF、反汇编、链接映射和 SHA256 清单。
