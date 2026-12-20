# A：定时器接口交接

## 文件与签名
声明：include/kernel/arch.h
实现：arch/riscv/timer.c

void arch_timer_init(uint64_t interval_ticks);
void arch_timer_rearm(void);
void arch_timer_stop(void);

保留低层arch_time_read()和arch_set_timer(absolute_deadline)。

## 调用规则
单hart，三项接口均要求全局SIE关闭。
init要求非零间隔且当前未初始化；设置now+interval并启用STIE，
不打开全局SIE。间隔单位是平台timebase tick，由调用方提供。
rearm要求已初始化，从当前时间安排下一次，不补计错过的周期。
中断处理应先rearm清除当前到期条件，再调用proc_tick。
stop关闭STIE并取消deadline，允许之后重新init。
其他sie位保留；接口不负责进程计数、调度、锁或资源所有权。
停止后不得继续调用rearm，除非重新初始化。
使用这组周期接口时，不要由其他代码随意调用低层set_timer改变deadline。

## 验证
独立接口测试：裸地址、Sv39各6次中断，初始化、重置、停止、重启通过。
固定B提交3642dc6cd32e43999c8c04d54a0f2cf79e2ff142：
真实proc.c、sync.c与A当前内存实现共同链接，
裸地址和Sv39各6次中断调用proc_tick(false)，启动计数准确。
两种测试镜像均无未定义符号。
已有架构18项、内核中断4项回归通过。

证据：docs/evidence/A_TIMER_API/。
构建及运行命令见timer_api和real_b_tick下commands.json。
原命令含build目录固定快照路径；非作者复现须先按source-manifest
指定提交导出对应B文件，不能假定快照目录已存在。

## 尚未交付的集成
当前回调位于测试处理函数中，尚非统一生产trap分发。
该B提交proc_tick(true)、proc_fault、调度及生命周期仍为未实现诊断。
不能将本测试记为用户态抢占或完整进程运行通过。
用户trap正式接入需继续约定回调的锁、中断、调度及返回条件。
固定平台测试按10MHz时基使用100000 ticks；未实现运行时DTB解析。
