# H2 第三次交接：用户态 Trap 与时间片抢占

开发基线：c2c0457a8fcd32b92e61c44d960c1f0c53a4f7a0。B 联调基线 d6483b2。

## 接口约定

共享 trampoline 保存用户寄存器及 EPC，切回内核页表和栈。入口恢复内核 gp 和可返回的内核中断向量。用户 ecall 由 A 推进 EPC 一次（4 字节），再交给 B 的 syscall_dispatch。定时器中断不推进 EPC。A 重装时钟一次，再调用 proc_user_timer_return(tf, entry_status)，由 B 计时并处理抢占。恢复后核对进程、Trapframe 和 EPC，从当前进程重新取得返回参数。S 态与 Idle 沿用 proc_tick(false)。

## 验收与复现

在仓库根目录运行 `make -B MODE=h2-user run`。单核 RV64 QEMU virt，128 MiB，OpenSBI，Sv39。两个用户进程分别执行 getpid 并进入不主动让出 CPU 的循环。每片 5 Tick，观察 A、B、A、B，随后 A 在第 21 Tick 计时完成时达到测试终点。此时 A、B 分别累计 11、10 个用户 Tick。检查用户栈标记、部分寄存器、循环进度和计时一致性。串口应出现 `H2: user preemption PASS`，随后测试停表等待，使用 Ctrl-A X 退出。

本次共 10 个模式，包含上一轮 9 个回归模式。h2-irq-fault 预期 scause=2 及 fatal kernel trap。原始运行摘要、串口、构建和符号记录见 `docs/evidence/H2_USER_PREEMPT/`，scheduler.log 为调度器反汇编节选。

## 范围

本轮在 h2-user 专项模式验证，normal 仅做启动回归。未覆盖全部寄存器、长时间压力、多核、Fork 双返回、Wait/Exit 联合生命周期及非空 FD/cwd 的资源管理。
