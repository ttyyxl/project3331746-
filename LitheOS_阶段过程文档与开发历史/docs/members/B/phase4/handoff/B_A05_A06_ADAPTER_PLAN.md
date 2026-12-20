# A05 / A06 接入现状和下一步

基线 79e07d8。B 已实现私有适配器 kernel/workload_a.c，实际绑定 A 头文件和编译单元。tests/b46_entry.mk 与 b46_entry.c 用链接器包裹入口，仅供隔离验证。正式入口集成时去掉测试包裹，由平台启动路径调用一次配置读取，交给 B 消费。勿在已有 BOOT 会话中再次调用 trace_begin。

## A05

1. 会话所有者在写入之前以真实 run_id、boot_id、git_commit、disk_version 开始，保持一份 seq、成功写计数和屏障计数。A 负责序列化、序号、事件行编码及最后计数；B 不发第二份 BOOT。诊断目标无磁盘，显式版本 0。
2. kernel/workload.c 的 b_observe 设置活动 op_id，经 emit_op 调 trace_op_begin(uint64_t,const char *,const char *,uint64_t)，运行真实 syscall 一次，保留有符号返回值。writes 直接绑定 uint64_t trace_write_count(void)。trace_op_end(uint64_t,int64_t) 自行写入当时的 after_write_index，B 不覆盖它。
3. 失败操作仍发 END。结束时清空活动 ID，释放资源并由调度器回收后调用 finish。正式 finish 的实现必须区分启动失败、工作负载退出和已确认的恢复结果。trace_end 只证明轨迹结束。不能因记录完整而视为业务成功。
4. 仅单 hart，同步借用事件，不在 IRQ、设备、FS、file 自旋锁内调用，禁止递归和异步留指针。A 负责保证 IRQ 无普通输出穿插。测试见 cursor.txt（Host 非零游标）、combined.txt（真实错误 syscall）。

## A06

- A 已交付 int block_write_ctx(blkno_t,const void *,enum trace_write_phase,uint64_t)，上下文按调用传入。B 负载不直接写盘。A 的完成事件提供 block、length、data_b64、data_crc32、write_index、phase、txn_id。tools/crash/core.py 解析并按实际字节重建。旧写走 NONE/0。provider2.txt 验证 9 个 phase、12 写、15 事件和终盘，阶段由测试指定。
- TX_BEGIN 需要 txn_id、reserve、op_id；TX_COMMITTED 和 TX_CLEAN 带写游标；TX_ABORT 带 errno。RECOVERY_BEGIN 带 empty/valid/invalid，RECOVERY_END 带 replayed_blocks、result、after_write_index。屏障携带 fence_index 和写游标。Host 编码样本仅验证字段和共享计数。consume.txt 验证拒绝 WRITE_ERROR 以及混合轨迹冒充恢复。B 不制造事务和恢复事件。
- 后续接线涉及 kernel/init.c 的发布条件、kernel/workload.c 的恢复完成保护及 workload_a.c 的正式分发。A 需提供可在运行期安全调用的串行块请求、配置分发点、恢复专用启动路由与明确终止状态。当前提前拒绝恢复，禁止仅凭挂载状态宣布成功。
- 后续测试应覆盖进程交替写与 IRQ 干扰、错误不递增、同一 boot 内 OP/TX 关联与顺序、模型屏障、恢复失败不启动普通用户、二次前缀和终盘核验。未执行完整运行期恢复验收。
