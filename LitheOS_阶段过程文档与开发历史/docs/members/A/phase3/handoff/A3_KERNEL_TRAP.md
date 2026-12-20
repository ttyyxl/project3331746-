# A3：进程集成用内核trap入口

## 接口
void arch_proc_trap_init(void);

声明：include/kernel/arch.h。
入口：arch/riscv/proc_kernel_entry.S。
分发：arch/riscv/proc_trap.c。

单hart，在启用中断源前安装；安装后全局SIE及sie均关闭。
调用方须已准备有效内核栈和当前地址空间中的入口映射。
之后可调用arch_timer_init(interval_ticks)，再按执行策略开启全局SIE。

## 内核时钟路径
保存整数寄存器、sepc和sstatus；
确认来自S模式且当前SIE关闭；
arch_timer_rearm()后调用proc_tick(false)；
检查回调返回时SIE仍关闭，再恢复现场返回。
此版本要求proc_tick(false)仅做计数且正常返回，不在回调中调度。
不持有A的自旋锁进入B回调。B应自行维护其计数锁。

## 验收
固定B提交3642dc6cd32e43999c8c04d54a0f2cf79e2ff142，
使用其真实proc.c、sync.c与A当前内存实现。
裸地址和Sv39模式均通过定时器计数、停止及重新启动测试。
两种模式的非法指令均进入scause=2的致命内核异常诊断。
时钟测试ELF无未定义符号。

证据：docs/evidence/A3_KERNEL_TRAP/。
测试：tests/proc_kernel_tick_test.c。
构建及运行命令在各证据目录commands.json。
命令引用build/timer-b-snapshot-01，复现前需导出固定B提交快照；
来源与哈希另见docs/evidence/A_TIMER_API/source-manifest.json。

## 限制
普通构建尚未默认链接此入口，集成时需显式链接入口、分发、
timer.c、trap.c及B实现，不能同时安装不同用途的分发入口。
不支持外部设备中断或嵌套中断；未接用户trap、syscall或故障退出。
不是调度器、抢占或完整用户进程运行验收。
测试宏加入后的正常路径尚未重新运行；该宏仅包围新增负向测试。
