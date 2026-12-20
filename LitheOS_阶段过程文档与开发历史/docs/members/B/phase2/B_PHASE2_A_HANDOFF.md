# A/B 架构接口交接

当前 836273e 合入的 include/kernel/arch.h 仅公开 IRQ 保存和恢复。main 的 mm/aspace.c 和 mm/uaccess.c 已实现 as_clone、as_trapframe、as_satp、as_destroy、copyout。B 不需要 A 重写这些函数。A2 17058f0 用于独立目标测试，A3 0abefff 为此前联合参考。两者均未合并到当前开发分支。

## 需要 A 接入或确认

1. 在正式构建中提供 arch_context_switch(struct context *, const struct context *) 与不返回的 arch_user_return(struct proc *) 及公共声明。B 当前有匹配的外部声明，无生产替身。首次返回需重新读取当前有效 aspace、trapframe、16 字节对齐内核栈和 as_satp，更新可信内核字段。
2. 生产启动安装可处理中断的内核向量，再初始化时钟源。确认支持 SIE 关闭且 STIE 启用时 WFI 被本地挂起事件唤醒；Idle 后短开 SIE 期间应进入内核向量。当前未发现正式 Idle helper，B 延用旧单 hart RV64 WFI 路径。若 A 后续封装则替换该局部等待函数。
3. 统一用户 Handler 完整保存用户寄存器，切换至正确内核栈、页表和向量。用户 ecall 仅由 A 推进 EPC 4 字节，再调用 syscall_dispatch。退出及 proc_fault 不返回。可返回路径重新获取 proc_current 和 Trapframe，禁止跨调度复用旧指针。
4. 硬件定时器先由 A rearm 一次。S 态只调用 proc_tick(false)。U 态完整保存现场、无锁、SIE 关闭后仅调用 proc_user_timer_return(tf, status)，不要额外调用 proc_tick(true)。详见 B_PHASE2_A_INTERFACE_REQUEST.md。恢复时从当前进程返回。确认用户返回路径允许正式 STIE 配置，不依赖测试宏。
5. 合并版 main 尚缺完整用户入口与正式架构链接。不要把 tests/proc_lifecycle_target_stubs.c 或 --wrap=arch_user_return 放入生产镜像。

## 联合验收门槛

生产用户 Trap、用户 Fork 双返回和硬件抢占均为 BLOCKED_BY_A。用不主动让出的两个 U 态计算进程验证多轮交替、用户寄存器/EPC/栈连续性及 user_ticks 增长。再验证用户 Fork 后独立写页、父 Wait 阻塞恢复、Sleep 到期、异常状态传递。保存双方提交、真实链接表、串口和独立新目录。已交付的六组旧证据不覆盖、不重跑。
