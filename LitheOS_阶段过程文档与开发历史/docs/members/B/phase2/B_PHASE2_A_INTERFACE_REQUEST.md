# A 接口交接与接入请求

适用 836273e 工作区。main 指已合入的 c4129ed。A2 17058f0 和 A3 0abefff 只用于核对参考签名，均未作为生产基线。当前 include/kernel/arch.h 仅声明 arch_irq_save 和 arch_irq_restore。下表缺项均属 A 架构层，B 不提供同名生产替身。

## 最小接入改动

B 已公开 void proc_user_timer_return(struct trapframe *tf, uint64_t entry_status)。只在确认用户来源的 supervisor timer、完整保存用户态寄存器、切入正确内核栈和地址空间、恢复可用内核向量、无锁且 SIE 关闭后调用。entry_status 是本次硬件 Trap 的 sstatus 快照，不能传入下一次 sret 的目标值。

A3 arch/riscv/proc_user_trap.c 的定时分支已有 arch_timer_rearm() 和 proc_tick(true)。接入时保留前者，将后者替换为下方第二行，且必须处于允许调度的返回边界。若分发函数尚不能调度，须将 B 回调整体移至安全返回点。

```c
arch_timer_rearm();
proc_user_timer_return(tf, status);
```

每个事件只重装一次，只调用一次 B 回调。不要再额外调用 proc_tick(true) 或 proc_preempt_if_needed()。S 态和 Idle 中断重装后只调用 proc_tick(false)。B 不写 sepc、SPIE、satp 或 stvec。回调可能挂起，恢复后 A 重新读取当前进程和有效帧，配置 SPP=U、SPIE 和中断源再 sret。用户 ecall 由 A 推进 EPC 一次；异步定时器不得推进 EPC。非法 SPP、SIE、非当前帧或恢复错位属于内核契约错误，B panic。

## A 架构缺项逐项核对

| 参考签名 | 当前定义和声明 | 调用方 → 被调用方，输入输出 | 异常及接入责任 |
|---|---|---|---|
| void arch_context_switch(struct context *old, const struct context *next) | main 无，B 局部 extern；A2 context_switch.S 有 | B 调度、睡眠、退出、让出 → A；保存 old、加载 next，原上下文再获调度时返回 | A 正式导出并链接。SIE=0、无锁、不同活栈、16 字节对齐；无错误返回。B 调用点已备 |
| void arch_timer_init(uint64_t interval_ticks) | main 无；A2 timer.c 有 | A 启动 → A 时钟；时间基准间隔，设置首次截止及 STIE | A 在向量安装后调用，零间隔、重复启动或溢出拒绝。B 不初始化 |
| void arch_timer_rearm(void) | main 无；A2 timer.c 有 | A IRQ → A 时钟；按当前时间设置下一截止 | A 负责未启动、溢出、SIE 状态检查。B 不重复调用 |
| void arch_kernel_irq_entry(void) | main 无；A2 汇编入口 | stvec → A 汇编 → 内核分发；保存现场并 sret | A 选正式向量，错误来源转内核错误。B 不接管汇编 |
| void arch_kernel_irq_dispatch(uint64_t cause, uint64_t epc, uint64_t tval, uint64_t status) | main 无；本地仅 Idle 测试适配，A3 正式候选为 arch_proc_kernel_dispatch 同参 | 内核向量 → A 解码 → proc_tick(false)；返回原内核现场 | A 处理非时钟异常，不调度内核。B 回调已有，不要求两套同名入口同时存在 |
| void arch_trap_init(void) | main 无；A2 trap.c 有，A3 另有 arch_proc_trap_init | 启动 → A 向量安装，无返回值 | A 检查向量及 STIE 顺序。A3 进程初始化会清 sie，不可在每次返回时用它代替恢复向量 |
| _Noreturn void arch_user_trap_handler(uint64_t cause, uint64_t epc, uint64_t tval, uint64_t status) | main 无；A3 user_trap_entry.S 跳入的同名实现见探针与测试 | A 用户入口 → 分发和最终返回；当前帧从进程取得 | A 提供生产绑定，禁止用测试全局进程。B 可接 syscall、fault 和定时回调 |
| void arch_proc_user_dispatch(struct trapframe *tf, uint64_t cause, uint64_t epc, uint64_t tval, uint64_t status) | main 无；A3 proc_user_trap.c 有 | A Handler → syscall_dispatch、proc_fault 或新回调；普通路径返回 | A 校验来源、EPC 和异常类别。未知中断不能伪装成用户异常。B 已适配 |
| _Noreturn void arch_user_return(struct proc *p) | main 无，B 局部 extern；A2/A3 proc_return.c 有 | B fork_first_user_return 或 A Handler → A；读取当前有效 aspace、TF、栈顶和 as_satp | A 提供公开声明与链接，拒绝无效配对。B 已检查当前子进程及 a0 |
| _Noreturn void arch_enter_user(struct trapframe *tf, uint64_t user_satp, uint64_t kernel_stack_top, uint64_t hart_id) | main 无；A3 user_return.c 有，普通构建限制中断源 | A 返回封装 → trampoline → sret；重写可信内核字段 | A 校验 Sv39、对齐和 hart，补正式 STIE 策略。B 不写 CSR 或内核可信字段 |

## 共享 trampoline 仍需 A 处理

main 的 mm/aspace.c 只给新空间建立私有 Trapframe 映射。clone_user_tree 特判 AS_TRAPFRAME，对其他非用户叶项会 panic；as_destroy 也注明需扩展共享映射处理。A 需使 as_create、as_clone、as_destroy 和内核页表统一支持相同的 supervisor-only trampoline 别名。克隆不得将共享代码当作私有用户页或重复映射，销毁不得释放共享物理页。无需新增 B 页表接口。

## 联验要求

用普通构建、正式用户向量、无 --wrap、无注入 Tick 的两个 U 态计算进程验证交替、用户寄存器和 EPC 连续性。另验 Fork 双返回、独立写页、Wait 错误重试、Sleep 和用户异常退出。保存新构建的提交、符号、映射及串口。旧六组 A 证据保持独立。
