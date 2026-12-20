# 致 A · 第四阶段接口交接

2026-12-18，B 基线 a9d4193。按正式分工 V2 第四、六、七、八节与契约 V1。下表提交缩写指 GitHub 实际分支快照，两个分支不能按同一个可运行内核计。

- feat/a-p3-uart-rx，721d7627804b32cfb46fc696f6e4e2633ba027a4
- A4，cf309c6ab4f5bfb1660c2645d1c89db3cd97e828

**请优先交付 A04–A06 的运行期配置和事件通路**，并给出同一个 kernel.elf 的构建命令、SHA256、串口原文与配置样例。正式契约只定义部分函数名，未命名处按行为交接，不要求采用新增 ABI。

|编号|接口|契约要求|提交|状态|现有实现|B 消费方式|未完成内容|验收标准|阻塞影响|
|---|---|---|---|---|---|---|---|---|---|
|A01|uart_read|§2、8，IRQ 入队，空时睡眠|721d762|COMPLETE|Makefile UART_INPUT=1、arch/riscv/kernel_irq.c、kernel/uart_rx.c|B 提供 proc_sleep/wakeup，用户 Shell 编辑字节|候选已验证，需与 C 控制台编入同一目标|原始读六轮唤醒且无丢字，联合再测 FD0|原始接收无阻塞，INT09 等 C|
|A02|aspace、copyin/out/instr、mem_stats、trap|§5，整段预验、独立子页表、用户异常隔离|721d762|PARTIAL|mm/、arch/riscv/proc_user_trap.c、user_return.c|B syscall、fork、ps、meminfo|共同版本复测跨页失败及只读映射|INT02/03，坏第二页 EFAULT，偏移不动，wait 后回收|真实 FD 负例|
|A03|block_read/write、block_get_caps、storage_fence|§9，同步单请求，512 B，默认模型|cf309c6|PARTIAL|include/kernel/block.h、drivers/virtio_blk.c|B 记录完成字节，C 发 I/O|确认运行时序列化、错误后 DMA 隔离及 C 接入|成功前缀终盘一致，失败停服或隔离，真实 flush 不支持时 -ENOTSUP|INT19/20 联合|
|A04|fw_cfg 只读启动配置|§14、19，默认 normal，区分 workload 与 recovery-only|cf309c6|PARTIAL|drivers/trace_host.c 只读 run_id、boot_id|tools/crash/core.py 传 opt/litheos/ 下五个文件|读取 mode、scenario、journal，校验并分发给 B/C|同一 ELF 切换 6×2 负载、恢复专用启动，未知值明确失败，不改盘|全部 V1 自动启动|
|A05|统一运行期事件通路|§14，BOOT 先行，seq 从 1 连续，单行 ≤1536 B|cf309c6|MISSING|include/kernel/trace.h 仅启动期，要求关中断且无并发|B 的 kernel/workload.h 中 writes、emit、finish 回调须接同一计数源|可串行提交 OP/TX/RECOVERY 与读写事件，排除日志交织|OP_END 游标等于完成写数，末尾唯一 TRACE_END，计数含自身|INT14–17|
|A06|trace_write_ok/error、trace_model_fence、trace_end|§14，完成时输出不可变快照，C 传 phase/txn_id|cf309c6|PARTIAL|drivers/virtio_blk.c:430 → drivers/trace.c，当前 NONE/0|parse、prefixes、validate_ops|接 C 上下文，disk_version=1，保留失败和屏障顺序|裸块 12 写已过，另需 V1 的日志、直接写和恢复写，损坏行拒绝|提交边界与恢复写归因|
|A07|tools/fsck/main.py|§15，F01–F12，只读，结构与语义分列|cf309c6|COMPLETE|tools/fsck/ 独立 CLI|batch.py 传 --image、--expect、--json|本批已验证消费子集，坏盘全集与最终业务盘待联合复核|0 双通过，1 不一致，2 环境，3 待恢复，4 坏日志，核对 image_sha256|现有 CLI 可用，待真实终盘|

## 联接顺序与实测边界

1. 请在任何写前建立 BOOT 身份。B 为每次启动生成独立 boot_id。mode 传 workload 或 recovery-only，journal 传 log 或 no-log，scenario 传 create、overwrite、append、mkdir、unlink、reuse 之一。裸块 block-probe 属于版本 0。运行时不得把缺配置的测试启动当普通成功。
2. B 在 init_boot_start 前消费 b_configure，配置含回调，emit 仅在调用期间借用事件。A 提供真实计数与输出能力后由 B 接线。C 在挂载前接收策略。恢复失败保留诊断，成功后 recovery-only 不发布 init。日志归属和 OP 号由 B/C 提供，A 不推断。
3. UART 的 int uart_read(void *, size_t) 使用内核缓冲，零长度 0，非法参数 -EINVAL，未就绪 -EAGAIN，无进程 -EPERM，允许短读。256 字节队列满时统计丢失。中断只持短锁，读者 while 重查。上批 fourth/serial.txt 的私有测试入口不代表 C Console。
4. 复核材料见同目录 providers.txt、audit.sh、audit.txt、a/probe/、c/、provider.txt。A4 明确源码版本的复测通过 13 个前缀及逐字节终盘比较。六次初始语义检查只验证同一初盘 /probe 缺失。真实 flush 未验证，默认只用 model-ordered-512。
