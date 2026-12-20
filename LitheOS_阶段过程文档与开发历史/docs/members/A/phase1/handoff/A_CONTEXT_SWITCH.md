# A：内核上下文切换接口交接

## 接口
声明：include/kernel/arch.h
实现：arch/riscv/context_switch.S

void arch_context_switch(struct context *old, const struct context *next);

old为保存输出，next为恢复输入，二者不得重叠。
struct context沿用include/kernel/proc.h，112字节；
汇编使用include/kernel/asm_offsets.h中的CTX偏移。

## 调用约定与所有权
- 调用方关闭本地中断，独占两个有效上下文，并保证上下文和栈存活。
- 保存及恢复ra、sp、s0-s11；其他寄存器遵循C调用约定。
- 两上下文使用同一内核地址空间、gp和hart tp。
- 不修改satp、CSR、当前进程、PCB状态或资源所有权。
- 新上下文初始化ra为入口、sp为16字节对齐的栈顶。
- 首次入口不能直接返回，退出或转移执行由B管理。
- 原调用仅在该上下文以后被恢复时返回；返回值为void。
- 不能直接以此接口代替异步trap现场保存。
- 不在本接口内增减锁嵌套计数；跨切换锁及中断规则由B调度器约定。

## 已验证
tests/context_switch_test.c及tests/context_switch_regs.S。
裸地址、Sv39两种模式通过独立栈33次往返、s0-s11与SP探针、
局部变量保留、执行顺序及栈页回收检查，ELF无未定义符号。
工作上下文使用与主上下文不同的寄存器测试值。
证据：docs/evidence/A_context_switch/。
原始构建产物：build/context-switch-regs-01/。

## 边界
本次不包含B调度器、抢占、生命周期或sleep/wakeup接入。
未宣称两个进程已运行；这是两个内核上下文的协作切换测试。
本接口尚未加入普通内核构建，B集成时须链接实现文件。
