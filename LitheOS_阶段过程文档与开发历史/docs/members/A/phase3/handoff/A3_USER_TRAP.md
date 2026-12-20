# A3：用户trap分发层交接

## 接口
声明：include/kernel/arch.h
实现：arch/riscv/proc_user_trap.c

void arch_proc_user_dispatch(struct trapframe *tf, uint64_t cause,
                             uint64_t epc, uint64_t tval, uint64_t status);

调用前：完整用户现场已保存，SPP=U，全局SIE关闭，
tf有效且tf->epc等于观察到的sepc，调用方没有持有自旋锁。

## 分发规则
- 用户ecall：先将tf->epc加4，再调用syscall_dispatch(tf)。
- 用户定时器中断：先arch_timer_rearm，再proc_tick(true)，不推进epc。
- 其他同步异常（cause为0至31，排除已处理ecall）交给proc_fault(reason)。
- 不支持的中断交给致命诊断，不能误当用户同步异常。
- 返回的回调必须保持SIE关闭。
- 成功exec可能替换或释放旧trapframe；分发返回后不再访问旧tf。
  调用者必须重新取得当前进程与trapframe后准备返回用户态。
- 定时器须已用arch_timer_init初始化。
- 用户tick发生调度的锁和返回规则仍需与B正式集成确认。

## 复现
python3 tools/check_proc_user.py

脚本自行从固定B提交3642dc6cd32e43999c8c04d54a0f2cf79e2ff142
导出所需文件到独立build目录，编译、运行并记录命令和源码哈希。
要求本地有该Git对象、RV64交叉工具链和QEMU。
证据目录：docs/evidence/A3_USER_TRAP/。

## 四项实际结果
1. c-dispatch：真实B分派，检查返回值、epc和无关寄存器保持，通过。
2. user-ecall：真实U模式三次ecall及前两次用户态恢复，通过。
   未知号返回ENOSYS；无当前进程GETPID返回EAGAIN；UPTIME返回预置2 ticks。
3. user-fault：真实U模式非法指令交给真实B proc_fault，通过精确诊断。
4. user-timer：真实U模式执行有进展后收到时钟中断，
   交给真实B proc_tick(true)，通过精确诊断。

四项均检查无未定义符号并记录原始串口。
最后一轮统一回归使用最终测试源码，四项全部通过。

## 完成范围与限制
真实U模式测试使用测试夹具持有的地址空间和内核栈，
夹具实现arch_user_trap_handler并在ecall后调用已有arch_enter_user。
未实现生产current-process查询与arch_user_return的统一处理器。
普通构建尚未默认链接此分发文件。

固定B版本的proc_fault和proc_tick(true)仍报告v0.1功能不可用。
负向用例通过只证明路由到预期B诊断；
不代表用户异常能仅终止当前进程或用户时钟能抢占调度。
测试保留当前执行栈和地址空间，不宣称退出回收通过。
尚未接入ELF加载、完整生命周期、sleep/wakeup或生产调度器。

来源、工具版本、构建及QEMU命令、ELF哈希和源码哈希均见证据。
归档仅包含日志和JSON，不包含ELF或B快照源码。
