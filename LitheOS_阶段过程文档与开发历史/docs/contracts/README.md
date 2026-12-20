# 公共接口与验收口径

[原始 V1 设计稿](V1-design.md)来自团队交接材料，保留当时的候选原型。查实际调用时先看下表、[三方约定](../integration/reviews/ABC_FINAL_ACCEPTANCE_INDEX.md)与[签收记录](../integration/reviews/ABC_FINAL_SIGNOFF.md)，具体声明以相应版本的头文件为准。

| 边界 | 联合验收采用的约定 | 实现入口 |
|---|---|---|
| 目录枚举 | dirent_v1 长 40 字节、对齐 4，字段偏移 0、4、8、36。用户态布局与盘上目录格式分别核对 | [用户 ABI](../../include/uapi/abi.h)、[磁盘格式](../../include/shared/fs_disk.h) |
| 挂载 | B 先设策略再挂载。fs_mount 返回 0 或负错误码，内部只恢复一次。失败中止启动。fs_root 为借用引用，长期 cwd 另取并归还引用 | [文件系统](../../include/kernel/fs.h) |
| 文件写入 | B 串行化同一打开文件的用户请求，分片前检查整体容量。C 检查各片并更新偏移和事务。8 个直接块加 128 个间接数据块，最大 69,632 字节 | [文件对象](../members/C/phase3/handoff/C_P3_FILES.md) |
| 事务 | 同次挂载编号递增，Abort 消耗编号。恢复有效事务后从下一编号继续，干净重启可从 1 开始，溢出拒绝回绕。跨启动按 run_id、boot_id、txn_id 关联 | [Journal](../../include/kernel/journal.h) |
| 设备写计数 | 每次驱动确认成功的 512 B 写计一次。实验取起止差，不叠加日志局部计数。统计失败清零快照，B 对无效 version 或 size 返回 -EIO | [块层](../../include/kernel/block.h)、[计数验证](../integration/handoff/ABC_UNIFIED_COUNTER.md) |
