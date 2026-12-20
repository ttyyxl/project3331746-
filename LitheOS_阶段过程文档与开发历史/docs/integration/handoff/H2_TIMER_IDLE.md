# H2 第二次交接：内核中断、定时器与 Idle 唤醒

基线：H2 816918a，B d6483b2。验收环境：单核 RV64 QEMU virt、OpenSBI、128 MiB。

A 在内核定时器中断中先执行 arch_timer_rearm()，再调用 B 的 proc_tick(false) 一次。初始化会清除 sie；恢复内核向量使用 arch_kernel_vector_restore() 保留 STIE。其他异常进入内核诊断。

h2-idle 和 h2-idle-paging 使用真实调度器、上下文切换、地址空间和页分配器。内核线程依次睡眠 1、2、3 Tick，第 1、3、6 Tick 唤醒，第 7 Tick 检查 ZOMBIE、内核栈释放、地址空间解绑及空闲页恢复。测试观察函数只在 Idle 验收模式启用。反汇编可检查 WFI 指令，串口记录唤醒结果，未单独统计 WFI 执行次数。

复现：在仓库根目录运行 `make -B MODE=h2-idle run`，切换 MODE 可复现其余模式。看到终态后使用 Ctrl-A X 退出 QEMU。h2-irq-fault 预期非法指令 scause=2 并出现 fatal kernel trap。其余模式不应 panic。

本次以 H2-03B 的 9 组回归为准，包含 H2-03A 的 7 组。证据位于 docs/evidence/H2_TIMER_IDLE，run.json 保存原始运行摘要，scheduler.log 为调度器反汇编节选。

normal 仍为启动回归。后续需验证 U 态抢占、Fork 双返回与 Wait/Exit。U 态时钟重装后只调用 proc_user_timer_return(tf, entry_status)，不重复计时。非空 FD/cwd 资源验收待 C 提供引用管理接口。

模式：h2-idle, h2-idle-paging, h2-irq, h2-irq-paging, h2-irq-fault, context, context-paging, normal, aspace
