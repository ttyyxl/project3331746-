# H2 第二阶段 AB 联合开发第 3 次上传过程记录

## 一、上传信息

- 日期：2026 年 12 月 13 日（北京时间）
- 仓库：GitHub `ttyyxl/project3331746-`，分支 `H2`
- 开发基线：`c2c0457a8fcd32b92e61c44d960c1f0c53a4f7a0`（H2X2）
- B 联调基线：`d6483b29081fafab98157c393a9b2aa31bc5166a`
- A3 架构参考：`a02986fb366eff3d877cbc3e99fffbb69c1ebcbf`
- 功能提交：`574f62d494854da98b92505f20b106c0f2b63bf1`
- 提交说明：`feat: integrate user trap return and validate real U-mode timer preemption`
- 本记录单独提交，提交说明为 `H2X3`。

## 二、开发与联调过程

H2-04A 核对源码包中 210 个文件的 SHA256，检查 A3 用户态返回路径与 B 的计时约定。A3 原有用户时钟分支直接调用 proc_tick(true)，B 的 proc_user_timer_return 已包含计时和抢占处理。为避免重复计时，本轮以 B 的回调替换原直接调用。

H2-04B 在共享 trampoline 保存用户现场、切换到内核页表和内核栈后，恢复内核 gp 及可返回的中断向量。用户 ecall 由 A 将 EPC 推进 4 字节，再交给 B 的 syscall_dispatch。异步时钟中断保持 EPC 不变，由 A 重装时钟一次，向 B 传入当前 Trapframe 和本次进入 Trap 的状态。恢复执行后核对进程、Trapframe 和 EPC，再从当前进程取得返回参数。

新增 h2-user 模式。两个用户进程分别调用 getpid，随后在各自用户栈上检查标记并持续循环，不主动让出 CPU。每个时间片 5 Tick，前四片按 A、B、A、B 运行，第 21 个 Tick 由 A 计时后到达测试终点。测试检查 A、B 分别累计 11、10 个用户 Tick，以及两进程恢复后均有执行进度。

## 三、验收结果

环境：Ubuntu 虚拟机，RV64 QEMU virt、OpenSBI、单核、128 MiB。运行目录：`build/h2-04b-20261213T150345371116Z`。本轮共 10 组，全部通过。

| 模式 | 验收结果 |
|---|---|
| `h2-user` | 两个用户进程完成 getpid、私有栈标记检查、时间片切换和恢复 |
| `h2-idle` | 定时睡眠、唤醒及退出回收通过，7 次 IRQ 对应 7 次 B 计时 |
| `h2-idle-paging` | Sv39 下调度、计时和回收检查通过 |
| `h2-irq` | 寄存器保护、周期中断、计时和停表通过 |
| `h2-irq-paging` | Sv39 下中断返回和停表通过 |
| `h2-irq-fault` | 故意触发非法指令，scause=2，按预期进入 fatal kernel trap |
| `context` | 33 轮上下文往返和栈恢复通过 |
| `context-paging` | Sv39 下 33 轮上下文往返和栈恢复通过 |
| `normal` | 基础启动回归通过 |
| `aspace` | 地址空间生命周期回归通过 |

用户态专项测试串口关键输出：

```text
H2: both U tasks getpid and private stacks OK
H2: four U slices A B A B and resume A OK
H2: user preemption PASS
```

## 四、归档与上传核对

- H2-04C 归档目录：[H2_USER_PREEMPT](https://github.com/ttyyxl/project3331746-/tree/42b37f3f9f7378bdcdf0a373896f0e52f2b35563/docs/evidence/H2_USER_PREEMPT)，共 45 个文件，包含运行摘要、日志与哈希清单。
- [技术交接文档](../handoff/H2_USER_PREEMPT.md) 记录接口约定及复现方法。`.gitattributes` 增加本轮日志保护规则。
- `git diff --cached --check` 通过。重新读取暂存区，核对 7 个源码文件及清单列出的证据哈希，确认交付范围共 54 个文件，新增 2121 行、删除 1 行。Python 缓存未纳入提交。
- 推送前执行 `git fetch origin`，对比 `HEAD...origin/H2`，仅本地领先一个提交。执行 `git push origin H2`，GitHub 的 H2 从 `c2c0457` 更新至 `574f62d`。
- 推送后 `git rev-parse HEAD` 与 `git rev-parse origin/H2` 均为上述功能提交，变更统计与暂存检查一致。

## 五、后续工作

本轮验证范围是单核 h2-user 专项模式，normal 仅验证基础启动。后续验收真实用户态 Fork 父子双返回、地址空间与内核栈独立性、Wait 阻塞唤醒及 Exit 回收。非空 FD/cwd 继承和回收待 C 提供引用管理接口后另行联调。
