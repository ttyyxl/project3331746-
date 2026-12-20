> 历史第六批交接。当前 A/C 接入状态见 [第七批运行期与启动接线](../acceptance/B_P4_RUNTIME_BOOT_STATUS.md)。

# 致 A · 第六次 A/B 交接

B 的 b_launch、writes、emit、finish 定义继续以 917b504 的 kernel/workload.h 为准。请以 feat/a-p4-runtime-trace@79e07d89f9e3cbd5a7bcf2c3cf8e703ab3d415ec 为当前候选基线。所有证据路径相对 docs/phase4/integration。

|项|正式定义与版本|B 已接入及证据|仍需 A 交付和验收|
|---|---|---|---|
|A04 配置|25f579fb07c5f44dfaba587d97a8d7fac77cd60e，boot_config_read(struct boot_config *)|B 私有 b_read_boot 或 b_accept_boot，parser.txt、combined.txt 两轮各 42 次，provider2.txt Host 14 项|明确正式分发调用点，关中断、I/O 前读一次，normal 走原入口，五项配置无串扰。说明 journal 分发责任、拒绝时的终态|
|A05 事件|79e07d8，trace_begin、trace_write_count、trace_op_begin/end、trace_end|OP 真实调用与共享游标已接，cursor.txt、raw/boots|指定唯一 BOOT/END 所有者和 finish 失败收尾，统一构建验证运行期 IRQ 无交织、全局 seq 连续|
|A06 块上下文|79e07d8，block_write_ctx、trace_write_ok_ctx/error_ctx、trace_model_fence|B 消费真实裸块上下文与字节，provider2.txt、raw/context|去除启动期限制前提供运行期串行化、错误隔离、调用锁约束，证明并发请求不会污染快照或计数|
|A06 TX 与恢复|79e07d8，trace_tx_begin/committed/abort/clean、trace_recovery_begin/end|Host 编码与 B 消费验证，consume.txt。真实恢复 BLOCKED|提供 recovery-only 入口、明确结果与结束信号；不得启动 init、写入配置或把挂载成功当恢复成功|
|用户内存|6deeb29da54548536e368966bfc53fee7ceb0527，as_user_bytes(const struct aspace *)|B4_A_USER_BYTES 下 proc_snapshot 持锁即查，ab.txt、exec.txt|统一目标纳入原始声明与实现，保留单 hart 关中断、不睡眠约束|
|UART RX|721d7627804b32cfb46fc696f6e4e2633ba027a4，uart_read(void *,size_t)|原始 IRQ 六轮，ab.txt，未改变 Console|合并目标确认 IRQ 不插入普通日志，保留原始字节语义|

请提供下一固定提交、构建命令、同一 ELF SHA256、配置文件、原始串口和退出码。可直接参考 [配置审计](../acceptance/A_CONFIGURATION_AUDIT.md)、[B 接口](../acceptance/B_WORKLOAD_INTERFACE_AUDIT.md) 和 [适配方案](B_A05_A06_ADAPTER_PLAN.md)。A 的候选 trace.h 顶部仍有 phase NONE/txn0 的旧描述，建议注明仅适用于旧写入口。未修改 A 文件。

C 侧第四阶段接口尚未纳入本轮审查，后续单独启动 C 审查及联合集成。
