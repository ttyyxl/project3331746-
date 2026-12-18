# A第三阶段UART RX候选交接

## 基线与范围

- 基线：6ae83a369811970640fade14b48fafa5afdaa098。
- 固定QEMU virt、单hart、UART IRQ10、PLIC supervisor context 1。
- UART_INPUT=1启用，默认构建不启用RX。
- 内核态和用户态外部中断路径均接入，PLIC页映射为Supervisor RW。
- 正式输入接口及错误语义见include/kernel/uart_rx.h。

## C Console接入契约

- uart_read(dst,n)只接受有效内核缓冲，支持短读，空缓冲时阻塞。
- 调用方不得持锁；接口保存和恢复入口SIE状态。
- 原始字节输入，不处理回显、行编辑、CR转换或EOF。
- C负责用户内存复制与Console语义，B负责Shell消费。
- IRQ只接收、更新缓冲和唤醒，不调用文件系统。
- 256字节软件缓冲满时丢弃新字节，保留已有数据。
- uart_rx_dropped()统计软件丢弃，不统计硬件overrun，不承诺无限突发无损。

## 已执行验证

- UART Host协议测试通过；完整Host回归57项通过。
- RV64分6批接收600字节，顺序及缓冲回绕通过。
- 测试计数确认至少6次真实proc_sleep及返回。
- U态UART外部中断收到Z，返回后用户态定时器继续运行。
- 关闭两项测试探针后，normal构建及启动通过，INIT退出7。
- 正式构建未见四个测试探针符号。
- 首次中断源掩码检查失败及修复后日志均保留。

## 测试开关

- UART_RX_VERIFY=1：首次进程在内核读取600字节后返回用户态。
- UART_USER_VERIFY=1：使用专用U态循环程序测试外部中断。
- 正式配置：UART_INPUT=1 UART_RX_VERIFY=0 UART_USER_VERIFY=0。
- 两个探针分别测试，不同时启用。

## 尚未完成

- C Console与B Shell联合接入及交互验收。
- 多读取者、持续过载及硬件错误的专项覆盖。
- 逐地址空间用户内存统计为独立任务，本次未实现。

## AI辅助记录

OpenAI Codex辅助生成实现、测试与命令；成员A在Ubuntu执行构建和QEMU验证。
