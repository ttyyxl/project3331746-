# LitheOS 成员 B 第二阶段实现报告

2026-12-13 · dev-B-phase2 · 836273e 上的未提交工作区

## 交付状态

| 范围 | 实现与检查结果 | 尚需证据 |
|---|---|---|
| P2-05A/B | 复用 scheduler_context。空队列复查、无锁 WFI、恢复 SIE 关闭、重新调度。多进程连续休眠 Host 通过 | 单进程真实定时器三轮唤醒及最后退出后的第四次中断，RV64 NOT_RUN |
| P2-06A | 每次 dispatch 重置 5 个用户 Tick 的时间片。proc_tick 仅记账、唤醒及标记，到安全点由 proc_preempt_if_needed 解锁后调用 proc_yield。Host 单进程、双进程、主动让出、睡眠恢复、内核 Tick 通过 | RV64 注入事件 NOT_RUN，硬件 U 态抢占 BLOCKED_BY_A |
| P2-07A | proc_fork 在 EMBRYO 中预留栈和 PID，用 as_clone 取得用户寄存器与独立映射，子 a0 清零，登记 parent，准备 arch_user_return，最后发布。Host 通过 | main 真实页表测试 NOT_RUN，首次返回 U 态 BLOCKED_BY_A |
| P2-08A/B | proc_wait 按表序只选直接子进程。非法写回保留 ZOMBIE，空地址不输出。Host 多子、孤儿、空表、重试、64 轮复用通过 | 真实阻塞续执行、用户页权限和页计数待 RV64 |
| P2-09 | syscall_dispatch 接入 Fork、Wait、Sleep、PS，保留 Exit、Getpid、Uptime 以及 Exec 的 -ENOSYS。Host 分发测试通过 | 生产用户 Trap 回路 BLOCKED_BY_A |
| FD/cwd | 非空 Fork 拒绝，保留现有资源所有权 | DEPENDENT_ON_C，未联调 |

## 关键约束与回滚

- 单 hart。调度器关闭全局 SIE 后复查就绪队列，无锁执行 WFI，本地 STIE 需由 A 保留。WFI 返回后短暂设置并清除 SIE，允许等待中的中断送达。没有使用伪造的 arch_irq_restore 标志。无中断源不能保证进展。
- 时间片、待切换标志和回收标志按 PCB 槽位存放，未改变公开 PCB 和系统调用编号。B 不重装定时器。PS 将最多 32 条记录放到临时页，释放表锁后 copyout，成功及失败均释放临时页。
- 栈失败恢复 UNUSED，已消费 PID 不倒退。clone 失败释放预留栈。绑定前由调用者销毁克隆，绑定后经 proc_unbind_aspace 销毁，再释放未发布的槽位。未访问私有页表。子进程继承已推进 EPC，as_satp 由架构返回层读取。
- wait_lock → table_lock。父进程扫描后保持 wait_lock 进入 proc_sleep，退出使用同一锁顺序再唤醒。全局等待通道允许其他父进程醒来后重新检查。占用 ZOMBIE 后释放两把锁进行 copyout，失败撤销占用。无子返回 -ECHILD。
- 退出切回 scheduler 后才销毁地址空间和内核栈。proc_finish_zombie_locked 独立核查最终释放条件，禁止在当前栈、busy 或持有资源时清槽。父先退出时解除父指针，已清理的僵尸立即回收，活孤儿退出后自动回收。无父的初始进程沿用原先保留 ZOMBIE 的语义。
- 支持范围为无 FD/cwd 的进程。未实现内核任意抢占、SMP、Exec 加载或文件系统。

## 本机实测与证据边界

Windows MSVC x64 直接编译并运行 10 组 C 程序，包括 Idle、时间片、Fork/Wait、Sleep/Mutex、Exit、地址空间绑定、调度切换、进程就绪队列、独立队列、系统调用。均通过。两个旧自测的 GCC __builtin_trap 在本机编译映射为 __debugbreak。另运行内核栈 Host Case 0–3，全部通过。Python 启动器 11 项及 ELF 检查 8 项通过。A2 快照依赖校验通过。新增失败注入覆盖栈耗尽、PCB 耗尽、克隆和绑定失败。首次运行准备失败与发布失败已检查回滚源码，未单独注入。

本机缺少 GNU Host 工具链。进程协议 Host 测试使用模拟中断、切换、地址空间和用户内存，不能证明真实栈切换。使用 libclang 13 按 riscv64-unknown-elf 和最小临时标准类型头做 C 语法检查，未执行 GNU 目标端编译、链接或 QEMU。Ubuntu 完整 discover 与真实 sync.c 测试仍需执行。

历史 A3 0abefff 与 B 5274201 的 Bare/Sv39 退出回收、Bare/Sv39 定时唤醒、用户退出及非法指令、未映射地址异常六组 PASS 均归 A 提供。未重跑，不能代替新基线验证。

## 2026-12-13 跨模块补充

以 B_PHASE2_DEPENDENCY_CLOSURE_REPORT.md 和两份 INTERFACE_REQUEST 为最新接入说明。B 增加 proc_user_timer_return(tf, entry_status)，由 A 在已重装时钟、保存完整帧后的安全边界调用一次。Fork 首次返回新增归属与 a0 校验，Wait 保留真实 copyout 路径。增加 Linux LP64 真实页表和阻塞续执行测试，跨只读页输出必须失败且前半段不变。当前 main 需要 A 补齐共享 trampoline、生产向量、真实返回和定时器接入。

本次复测 9 组 MSVC C 自测通过，3 个非法回调负例符合预期。Linux 新用例与 RV64 待执行。前文其他数字保留为上一轮记录。
