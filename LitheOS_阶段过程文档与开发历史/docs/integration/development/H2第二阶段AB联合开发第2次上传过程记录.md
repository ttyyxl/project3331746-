# H2 第二阶段 AB 联合开发第 2 次上传过程记录

## 一、上传信息

- 日期：2026 年 12 月 13 日（北京时间）
- 仓库：`ttyyxl/project3331746-`（GitHub），分支：`H2`
- 开发基线：`816918afee4dd4d39ef6fea9a1325061fd8f8cee`（H2X1）
- B 联调基线：`d6483b29081fafab98157c393a9b2aa31bc5166a`
- A 架构参考：`a02986fb366eff3d877cbc3e99fffbb69c1ebcbf`（A3，按文件选取）
- 功能提交：`62e02f5a3246da9ccda9f641723e1bcff0c98b78`
- 提交说明：`feat: integrate RV64 timer IRQ and validate scheduler idle wakeup with real address spaces`
- 本记录单独提交，提交说明为 `H2X2`。

## 二、开发与联调过程

在第一次上传的上下文切换、共享 trampoline 和 Sv39 分页基础上，接入可返回的内核中断入口和硬件定时器。启动时先安装内核向量，再启用定时器。运行中恢复向量时只修改 stvec，保留 STIE。

S 态定时器中断由 A 先执行一次 `arch_timer_rearm()`，再调用一次 B 的 `proc_tick(false)`。汇编入口恢复寄存器、sepc 和 sstatus 后执行 sret。其他异常进入诊断路径。

H2-03A 首次运行时，故障测试的 ELF 缺少独立的 `arch_kernel_vector_restore` 符号，检查在启动该组 QEMU 前停止。修订后，故障用例显式恢复并核对向量，再触发非法指令。保留符号检查，7 组测试全部通过。

H2-03B 使用 B 的真实调度器、运行队列和同步代码，配合 A 的内核中断路径、页分配器和真实地址空间。测试线程依次睡眠 1、2、3 个 Tick，分别在第 1、3、6 个 Tick 恢复运行。线程退出后，第 7 次中断检查 ZOMBIE 状态、内核栈释放、地址空间和 Trapframe 解绑，以及空闲页数恢复。

## 三、验收结果

环境：Ubuntu 虚拟机，RV64 QEMU virt，OpenSBI，单核，128 MiB。以 `build/h2-03b-20261213T144849882263Z` 的完整回归为准，包含 H2-03A 的 7 组，共 9 组，全部通过。

| 模式 | 核对结果 |
|---|---|
| `h2-idle` | 定时睡眠、唤醒及退出回收通过，7 次 IRQ 对应 7 次 B 计时 |
| `h2-idle-paging` | Sv39 下完成同样的调度、计时和回收检查 |
| `h2-irq` | 寄存器保护、周期中断与 B 计时一致、停表通过 |
| `h2-irq-paging` | Sv39 下完成中断返回与停表检查 |
| `h2-irq-fault` | 故意触发非法指令，scause=2，按预期进入 fatal kernel trap |
| `context` | 33 轮上下文往返及栈恢复通过 |
| `context-paging` | Sv39 下 33 轮上下文往返及栈恢复通过 |
| `normal` | 基础启动回归通过 |
| `aspace` | 地址空间生命周期回归通过 |

调度器反汇编包含 WFI，串口记录验证了睡眠和唤醒结果。未单独统计 WFI 执行次数。启动回归未挂载块设备，未验收磁盘读写。

## 四、归档与上传核对

- 验收证据：`docs/evidence/H2_TIMER_IDLE/`，共 41 个文件。`run.json` 保存运行结果，`manifest.json` 保存源码及证据哈希。
- 技术交接：`docs/handoff/H2_TIMER_IDLE.md`。在 `.gitattributes` 中增加本轮日志保护规则。
- 提交前执行 `git diff --cached --check`，重新读取暂存区并核对 SHA256。9 个源码文件、41 个证据文件、交接文档和日志配置共 52 个文件，新增 2173 行，删除 14 行。Python 缓存未提交。
- 推送前执行 `git fetch origin` 并对比 `HEAD...origin/H2`，仅本地领先 1 个提交。执行 `git push origin H2`，远端由 `816918a` 更新至 `62e02f5`。
- 推送后 `git rev-parse HEAD` 与 `git rev-parse origin/H2` 均为上述功能提交。此次仅更新 GitHub 的 H2 分支。

## 五、后续工作

下一步接入正式用户态 Trap 与返回路径。用户态定时器中断由 A 重装一次时钟，完整保存现场后调用 B 的 `proc_user_timer_return(tf, entry_status)`。B 内部负责计时和抢占，A 不重复调用 `proc_tick(true)`。

真实 U 态抢占、Fork 双返回和 Wait/Exit 仍待联合验收。非空 FD/cwd 的继承与回收待 C 提供文件和 inode 引用管理接口后另行验证。
