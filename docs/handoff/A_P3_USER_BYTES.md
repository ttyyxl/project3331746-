# A第三阶段逐地址空间用户内存统计

- 基线：6ae83a369811970640fade14b48fafa5afdaa098。
- 接口：uint64_t as_user_bytes(const struct aspace *as)，声明在mm.h。
- 统计实际映射的4KiB用户页，包括代码、数据、堆及用户栈。
- 不含页表、Supervisor trapframe/trampoline、内核栈。
- 结果按映射页计数，不是brk长度、全局分配量或PSS。
- NULL返回0；其他输入必须是有效且存活的地址空间。
- 调用方保证生命周期和映射稳定：单hart下关中断且不睡眠，
  或独占未运行地址空间。本接口不提供生命周期固定或内部锁。
- 查询不分配内存、不I/O、不调度、不改变IRQ状态。
- B负责接入procinfo_v1.user_bytes，避免无保护地保存地址空间指针后查询。
- 采用变更点缓存时，B需覆盖创建、Fork、sbrk、Exec和退出。
- 不得把未接入时的PCB零值标注为真实统计。
- RV64专项覆盖空空间、代码/栈、堆跨页增减、clone隔离、
  unmap、查询不分配及销毁资源回收；专项通过。
- 完整Host回归56项通过。
- 实际进程Fork/sbrk/Exec后的快照联合验收尚未完成。
- 初次构建的测试字符串转义错误及修复日志保留。
- OpenAI Codex辅助生成实现、测试及命令；成员A执行Ubuntu验证。
