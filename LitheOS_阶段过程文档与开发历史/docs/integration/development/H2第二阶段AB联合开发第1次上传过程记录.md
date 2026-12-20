# H2 第二阶段 AB 联合开发第 1 次上传过程记录

2026 年 12 月 13 日（北京时间）｜LitheOS｜GitHub `ttyyxl/project3331746-` · `H2`

## 1. 本次交付

在 B 的进程生命周期版本上接入 RV64 上下文切换和共享 trampoline，验证未分页与 Sv39 分页下的真实内核上下文往返。普通启动及地址空间自测也通过。四种构建均在 Ubuntu 虚拟机中验证，本记录依据该环境的终端输出和归档摘要整理。

| 版本角色 | Git 提交 |
|---|---|
| H2 首次功能提交 | `23923eba4703c29b769820fa65ac390f16fabad4` |
| B 固定基线、H2 父提交 | `d6483b29081fafab98157c393a9b2aa31bc5166a` |
| A3 实际选取源码的参考版本 | `a02986fb366eff3d877cbc3e99fffbb69c1ebcbf` |
| A2 对照版本，未单独合入 | `1820be2fa296214fcf67abca47f8f0b307010355` |
| 经 B 基线继承的 main、HB1 | `c4129ed`、`ebd59a3` |

H2 从 B 指定的提交建立。A 侧按文件选取 A3 中已有的上下文切换、页表、异常入口和测试实现，适配 H2 的头文件与 Makefile。没有将 A2、A3 整个分支合并到 H2。

## 2. 集成过程

1. 确认 B 基线包含 main 和 HB1，编译原始 normal 内核。原始默认链接清单尚未接入 B 调度器。
2. 用 B 的结构体定义检查汇编偏移：Trapframe 36 个字段、288 字节，context 14 个字段、112 字节。链接脚本为 trampoline 保留独立的 4 KiB 对齐页。用户地址空间创建时建立 supervisor RX 共享映射，克隆时识别共享代码，销毁时解除映射而不释放共享物理页。
3. 增加 context、context-paging 两个独立测试入口。首次分页编译发现 `kernel_dma_address` 缺少声明，在 `include/kernel/mm.h` 补齐与 `mm/kvm.c` 一致的声明后重新构建四种模式。仅最终成功批次计入本次验收。

## 3. QEMU 验收与证据

| 模式 | 结果 | 观察到的行为 |
|---|---|---|
| `context` | PASS | 未分页 33 轮上下文往返，s0–s11、SP 保持及栈回收 |
| `context-paging` | PASS | Sv39 下 33 轮往返；内核页表布局、DMA 地址、分页 UART、分配器及 TLB 重映射通过 |
| `normal` | PASS | 普通内核启动、IRQ 保存与恢复、早期平台接口通过 |
| `aspace` | PASS | 用户映射、深克隆、失败回滚、用户访问、堆调整、内存统计及生命周期通过 |

共 4 种模式、66 轮往返。四个 ELF 的未定义符号日志均为空。两种 context 测试使用独立内核入口，未验证两个用户进程之间的硬件时间片抢占。本轮没有挂载磁盘，普通启动和 aspace 的块设备不可用提示符合测试配置。

- 交接说明：`docs/handoff/H2_CONTEXT_PAGING.md`
- 归档摘要与哈希：`docs/evidence/H2_CONTEXT_PAGING/summary.json`、`manifest.json`
- 串口日志：`docs/evidence/H2_CONTEXT_PAGING/regression/` 下的 `context-serial.log`、`context-paging-serial.log`、`normal-serial.log`、`aspace-serial.log`。同目录还有构建、符号及未定义符号日志。
- Ubuntu 原始成功批次：`build/h2-02c-20261213T141633035834Z/`。清单的 base_commit 为测试前的 B 基线，受测文件由 source_sha256 标识。

在仓库根目录按模式复现（将 mode 替换为表中任一模式）：

```bash
mode=context-paging
make -B MODE="$mode" &&
riscv64-unknown-elf-nm -u "build/$mode/kernel.elf" &&
qemu-system-riscv64 -machine virt -bios default -m 128M -smp 1 -nographic -kernel "build/$mode/kernel.elf"
```

原验收每个模式记录 8 秒串口输出，核对成功标记、异常信息和 ELF 符号。手动复现时内核可能保持等待，需观察串口标记。

## 4. 提交和推送核对

暂存区核对了 15 个源码、构建及测试文件，20 个验收证据文件，1 份技术交接文档和 `.gitattributes`。共 37 个文件，新增 1,498 行、删除 13 行。源码及证据哈希核对通过。未跟踪的 `tools/__pycache__/` 未提交。

提交说明：`feat: integrate RV64 context switching and shared trampoline with Sv39 paging validation`。执行 `git push -u origin H2` 后 GitHub 返回 `[new branch] H2 -> H2`，本地 HEAD 与 origin/H2 均为上表功能提交。本文档在推送后单独整理，计划作为 H2X1 提交。

## 5. 双方约定及后续验收

B 保留 `d6483b2` 为固定联调基线。A 下一步先安装可返回的内核中断向量，再配置硬件定时器，验证 Idle/WFI 唤醒。S 态和 Idle 每个时钟事件由 A 重装一次后调用 `proc_tick(false)`。U 态完整保存现场后，A 重装一次并调用 `proc_user_timer_return(tf, entry_status)`，入口状态取本次 Trap 快照。B 内部计时并处理抢占，A 不再重复调用 `proc_tick(true)` 或抢占函数。

下一轮先使用无打开文件且 cwd 为空的进程，验证真实 U 态时间片抢占、Fork 双返回、独立地址空间、Wait、Exit、Sleep 和异常退出。保留 B 对非空 FD/cwd 的保护。等待 C 提供 `file_get`、`file_put`、`inode_get`、`inode_put` 后，由 B 接入文件和目录引用管理，再进行三方资源继承与回收验收。
