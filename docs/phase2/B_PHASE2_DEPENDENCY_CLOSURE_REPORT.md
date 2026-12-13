# 成员 B 跨模块依赖闭环审计

2026-12-13 · dev-B-phase2 · 836273e（父提交 15a156a、c4129ed）及本轮未提交工作区。生产状态按合并后的源码判定，未把其他引用、build 快照和 tests 替身计入生产实现。

## 结论

| 范围 | 当前状态 | 余项 |
|---|---|---|
| B 调度、Idle、Tick 记账、时间片请求及消费 | 实现完成，Windows Host 协议通过 | 真实 WFI 与中断唤醒待 Ubuntu；用户中断入口 BLOCKED_BY_A |
| Fork 构造、失败回滚、父子返回值、首次运行保护 | 已接正式 syscall_dispatch，Host 协议通过 | 使用正式用户返回、运行下一条用户指令 BLOCKED_BY_A |
| Wait、Exit、孤儿、槽位复用 | 已接 main copyout；协议 Host 通过 | 新 Linux 真内存用例及 RV64 S 态运行均 NOT_RUN |
| 正式用户 Trap、硬件抢占 | BLOCKED_BY_A | 需要 A 提供实际生产链接、时钟、向量、共享映射及返回路径，不只是签名确认 |
| FD/cwd | DEPENDENT_ON_C | C 尚未提供引用操作；未来 B 还需实现引用获取、回滚、释放及 fd 分发 |

## A 内存接口的实际调用

| 正式签名 | 头文件 → 生产实现 | 输入、输出、错误和 B 接入 |
|---|---|---|
| void *page_alloc(void)、void page_free(void *page) | include/kernel/mm.h → mm/page.c | 预留栈和 PS 临时页，OOM 返回 NULL 转 -ENOMEM。只能释放持有的活页，错误或重复释放 panic。退出后在调度器栈释放 |
| int as_clone(struct aspace *src, struct aspace **out) | mm.h → mm/aspace.c | proc_fork 调用，成功返回 0 和新空间，复制用户页、EPC 和用户整数寄存器。失败返回负错误并清理部分构造，B 回收预留槽位 |
| struct trapframe *as_trapframe(struct aspace *as) | mm.h → mm/aspace.c | 绑定和返回校验借用指针；空输入返回 NULL，生命周期随 as_destroy 结束 |
| uint64_t as_satp(const struct aspace *as) | mm.h → mm/aspace.c | 活空间得到 Sv39 SATP，调用前必须保证有效。参考 A3 的返回层使用，B 测试比较父子 SATP，不自行写页表 |
| int copyin(struct aspace *as, void *dst, uint64_t src, size_t len) | include/kernel/uaccess.h → mm/uaccess.c | 用户源到内核目标，测试读取独立数据与状态，成功 0，错误 -EINVAL/-EFAULT |
| int copyout(struct aspace *as, uint64_t dst, const void *src, size_t len) | uaccess.h → mm/uaccess.c | Wait 和 PS 将内核数据输出到用户地址，先全范围验证 PT_U、写权限与边界再复制，失败返回负错误。Wait 保留 ZOMBIE |

上述接口已由 A 提供，B 无需重写。A 的缺项、参考声明和修改责任见 B_PHASE2_A_INTERFACE_REQUEST.md。C 的逐项状态见 B_PHASE2_C_INTERFACE_REQUEST.md。

## 本轮调用链与测试

- include/kernel/proc.h、kernel/proc.c 新增 proc_user_timer_return。检查保存状态的 SPP/SIE、实际 SIE、锁深度、RUNNING、TF 归属及内核栈。调用 proc_tick(true)，在释放表锁后消费待抢占请求，恢复后检查同一进程与帧。内核 Tick 仅计时和唤醒。事件来源和重装由 A 负责。
- Fork 的首次上下文经 proc_first_run_entry → fork_first_user_return → arch_user_return。只在子帧设置 a0=0，父 a0 由 syscall_dispatch 写入 PID。未二次推进 EPC，未修改冻结布局、SYS_EXEC 或 A/C 代码。
- Wait 的 wait_lock → table_lock 顺序未变。占用 ZOMBIE 后释放双锁再写回，失败解除占用允许重试。调度器先释放退出进程的执行资源，再独立回收 PCB。Linux 侧通过链接器检查 copyout 前无锁，再转调真实实现。
- tests/proc_timeslice_host_selftest.c 与 test_proc_timeslice_host.py 新增回调轮转、错误帧、SPP 和 SIE 负例。proc_fork_wait_host_selftest.c 新增非空 cwd 拒绝。
- tests/phase2_linux_context.c、test_phase2_linux_context.py 新增 LP64 Linux 验收。使用 ucontext、模拟页分配及中断状态，链接真实 sync、proc、syscall、runqueue、pt、aspace、uaccess。与 proc_phase2_rv64.c 共用 34 轮生命周期测试，覆盖双返回、隔离写入、阻塞续执行、只读及未映射写回、跨页无部分写入、ZOMBIE 重试、回收后查无旧 PID 和页数恢复。run_phase2_life.py 增加新回调符号检查。
- 本机 MSVC x64 直接编译运行 9 组 C 自测通过，三个回调负例均按预期 panic 并退出 90。libclang 使用临时类型声明进行了 RV64 和 Linux 目标语法检查，无诊断。未在 Windows 运行 Linux ucontext 或 GNU RV64 编译、链接、QEMU。注入 Tick 不代表用户硬件抢占。历史 A 六组联合证据未重跑。

本轮后 B 的独立代码待 Ubuntu 验收。若 A 采纳当前入口，无须再改时间片算法。后续只在 A 最终头文件与链接确定后收敛本地 extern，接入生产启动并联验；待 C 契约稳定后另做资源适配。
