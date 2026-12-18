# A第四阶段事件与块写上下文候选

- 基线：25f579fb07c5f44dfaba587d97a8d7fac77cd60e，继承配置解析候选。
- 接口见include/kernel/trace.h及block.h。
- 事件共用BOOT身份、连续seq和成功写计数。
- 单hart下整条事件保存/关闭/恢复SIE，禁止调度、递归调用或IRQ内输出。
- 调用方不得持设备、FS或file自旋锁；中断路径不得输出普通串口日志。
- trace_write_count返回统一完成写计数；OP/TX/RECOVERY边界直接使用该计数。
- block_write_ctx显式携带phase/txn_id，原block_write保持NONE/0。
- 调用前快照及完成后事件沿用同一驱动路径。
- 写失败不增加成功写计数；含WRITE_ERROR轨迹不能用于纯前缀恢复证明。
- Host验证OP转义、INT64_MIN、中断状态恢复、TX/RECOVERY字段、
  9种phase、CRC及共享计数；人工样本不代表真实事务执行。
- QEMU原裸块轨迹15事件/12写/1屏障通过。
- QEMU上下文12次真实块写与整个终盘逐字节一致，phase由测试指定。
- 块驱动仍有启动期限制；运行期请求串行化尚未完成。
- B/C配置分发、恢复启动门禁、真实事务和恢复联合验收尚未完成。
- 本候选不代表A04至A06全部完成。
- OpenAI Codex辅助实现和命令，成员A执行Ubuntu构建与运行验证。
