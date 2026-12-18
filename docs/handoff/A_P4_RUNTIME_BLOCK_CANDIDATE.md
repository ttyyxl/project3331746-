# A 第四阶段运行期块设备候选交付

A 基线：79e07d89f9e3cbd5a7bcf2c3cf8e703ab3d415ec。B 验证提供方：920cc834648ff9974a33814f50551d8a770d53af。
本次提交号以包含本文件的 Git 提交为准。本交付不表示第四阶段整体完成。

## 接入契约

接口见 include/kernel/block.h：block_runtime_ops / block_runtime_enable()。
先 block_init()，在 SIE=0、sie=0 且调度消费者之前安装一次适配器；不支持卸载或重新配置。
A 复制回调指针；锁及代码必须永久存活。allowed() 拒绝 IRQ、非进程、递归、持自旋锁或不可睡眠上下文，不能只用 SIE 判断 IRQ 上下文。
lock() 使用独占睡眠锁，0 表示获得，负值表示未获得；unlock() 释放。所有回调以 SIE=0 进入并返回。
B mutex 的实际适配见归档 block_runtime_b_probe.c；生产接入需要 B 确认的上下文检查，测试中的进程状态观察不作为公开 ABI。
读、写、storage_fence 串行持有请求所有权，覆盖 DMA、完成、bounce 复制和事件输出；不持设备自旋锁等待 I/O 或输出整条事件。
等待保留调用者 SIE；SIE=0 的调用不会擅自开启 IRQ。调用者缓冲区只在同步调用期间使用；DMA 仅引用驱动自有页。
超时或非法完成后停止服务，保留可能仍被 DMA 使用的四页，不复用、不重试初始化。失败写可能已改变磁盘。
block_flush() 仍为 -ENOTSUP，storage_fence 仅为 model-ordered-512 完成边界，不是物理持久化刷新。
C 显式提供 phase/txn_id；A 不推断事务状态。

## 实际验证和证据

成员 A 在 Ubuntu 虚拟机执行两轮，每轮 none、timeout、bad-id 三组，六组 guest PASS。Windows 仅做代码与证据审查，未重跑 RV64。
第一轮为单调用者 IRQ 开启读写和故障停止服务，并构建旧 block-write-trace。
第二轮使用固定 B 的真实 scheduler/mutex/sync，两个内核工作进程有真实地址空间和栈；提交后测试 hook 强制 yield，触发实际竞争睡眠与唤醒。
检查定时器 IRQ、IRQ/递归调用拒绝、读回、锁所有权、进程页回收、DMA 页保留。
正常联合运行：8 WRITE_OK、8 MODEL_FENCE、共18事件；脚本核验 CRC、序号、trace 重放与完整终盘字节一致。
两组故障各 BOOT/WRITE_ERROR/TRACE_END 共3事件，不能用于纯成功写前缀恢复证明。
QEMU 由脚本看到 PASS 后终止，宿主退出码不代表客体主动正常关机。
工具版本见联合证据 environment.txt。初轮未保存版本，不补称已保存。
原始日志、命令、源码快照、哈希和结果见 docs/evidence/A_P4_RUNTIME_BLOCK；本地重新核对源码快照哈希、交付驱动/头文件、原始事件序号及 CRC。

## 复现

需 Python3、make、GNU RISC-V 工具链、QEMU 和含固定 B 对象的完整 Git 仓库：

    python3 -B tools/verify_a_p4_block_runtime.py /absolute/candidate
    python3 -B tools/verify_a_p4_block_runtime_b.py /absolute/candidate /absolute/formal-repo

归档的是实际使用的原始测试脚本，HEAD 断言为 A 基线79e07d8。提交后直接运行会拒绝；精确复现可在基线的隔离克隆应用归档 candidate.patch 并补入归档 probe，再运行，不要删除版本约束随意运行。
单轮构建：make -B MODE=block-write RUNTIME_PROBE=1；故障加 RUNTIME_FAULT=timeout 或 bad-id。
脚本创建一次性16MiB磁盘，未使用正式磁盘。生产构建不含测试专用 yield hook。

## 未完成及限制

- B/C 共同生产启动路径的适配器安装和 IRQ 上下文检查接线。
- Sv39 下的运行期竞争、DMA 转换及完整生产内核联合验证；本次联合运行 satp=0。
- 配置分发、写策略、恢复成功/失败与 INIT 启动门控。
- C 真实事务/恢复及 ABC 端到端验收；不能将 A02—A06 标记全部完成。
- 真实 FLUSH、多核、设备重置和超时 DMA 页回收未实现。

开发使用 AI 协助实现、脚本和文档；真实构建运行由成员 A 在虚拟机执行。此记录为交付说明，不虚构上传次数或已推送状态。
