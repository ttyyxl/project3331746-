# B 第四阶段 C 接口接入审计

本轮使用 A `663e14d08fb90a5fa0d6922ddd0ae687de03b81d`、B `387bded94a681ddaf5fb3ecb75c7fe6d95341391`、C `89c56483d1db38b0357ae68229cceaaa51e1287e`。B 生产代码与该固定 B 提交一致，本次增加验收程序与记录。构建只链接一份 A 块驱动，C 的 FS/Journal 使用固定提交的原始文件。A `01bb436` 相对 `663e14d` 仅增加过程记录。

## 已接入并验证的接口

|原审计项|当前结果|B 实际证据|
|---|---|---|
|P0 正式挂载及恢复结果|已接入 fs_mount，挂载统一执行恢复，失败停止，恢复专用完成后不发布 INIT|[5 项门禁](b410/gate/summary.json)|
|P0 日志策略|挂载前调用 fs_set_policy，日志与无日志使用相同布局|[最终矩阵](b410/matrix-summary.json)|
|P0 cwd/flags/out 创建、截断|正式 fs_open 已接入，修改前预留 FD，EMFILE 时不创建、不截断|[Shell 双启动](b410/shell/first/serial.log)|
|P0 相对路径与目录引用|相对 mkdir、chdir、打开与目录遍历通过。fs_root 借用引用，cwd 单独持有引用|同上及 B kernel/init.c|
|P0 file、Pipe、共享偏移|dup/fork 共享偏移，独立打开独立偏移，EOF/EPIPE 与资源回收通过|[容量竞争](b410/user/capacity/run/serial.log)|
|P0 操作与事务关联|真实用户态 OP_BEGIN/OP_END 与 C 事务关联通过，校验事务号、op_id、提交和清除顺序|[采集轨迹](b410/captures/)|
|P1 磁盘 Exec|fs_exec_open/pread/close 已接入。12,584 字节 ELF 经间接块真实执行，两次启动检查尾段及 BSS|[专项](b410/user/summary.json)|
|P1 stat、getdents、fsstat|元数据、目录游标、reserved 清零通过。设备计数直接透传，统计失败返回 EIO，64 位值及复制错误通过|[fsstat 串口](b410/user/stats/serial.log)|
|P1 容量边界|69,632 字节读写与重启通过。两个共享文件的子进程竞争，恰有一个 4,096 字节写入成功，另一请求 EFBIG；后续越界无新增写入|[容量结果](b410/user/capacity/summary.json)|
|P1 缓存引用与元数据错误|真实位图读取失败后 C 全快照清零，B 不复制无效结果。资源回收测试通过|[真实失败](b410/user/stats/serial.log)|

以上接口已满足本轮 B 的消费和实验测试。并未覆盖所有缓存故障注入、磁盘耗尽或提交写不确定情形。C 的原始测试归档仍由 C 提供，B 未收到 C9-evidence.tar.gz，未将其计作 B 复测证据。

## 共同确认的边界

C 已书面确认以下约定，B 本轮遵循。A 的最终 ABI 书面确认仍待提供。

- 用户态 dirent_v1 长度 40、对齐 4，字段偏移 0、4、8、36，reserved 输出为零。盘上目录项保持 32 字节。
- B 对一次用户 write 完整预检并串行化同一打开文件的请求，C 处理每片容量、共享偏移、事务和短写返回。B 普通文件 read/write 使用同一请求锁，保持有效文件引用。getdents 的目录偏移由 C 在单次调用内保护，stat/exec 不修改普通打开文件偏移。
- C 静态连续 file_table[128] 在 V1 集成期间保持有效对象地址稳定，供 B 的 128 项请求锁映射使用。
- fs_set_policy 在首次挂载前调用，fs_mount 成功 0、失败负错误码，同次启动不重复挂载。fs_root 返回借用引用。
- fs_stats 保留 void 接口。失败整份清零，B 检查 version/size，失败返回 -EIO，有效快照逐字节透传。
- raw_block_writes 为同次启动设备成功写请求累计值，不叠加 Journal 局部计数，实验采用启动内起止差值。

## 最终验收范围及剩余工作

日志模式初次恢复 262/262，恢复中再次崩溃 637/637。无日志模式 61/83 通过，22 个结构错误保留。共 982 次恢复均正常退出，全部样本已逐例复核。fsstat 真实用户态、12,584 字节 ELF、并发 EFBIG、Shell 双启动及 Host 回归通过。

没有发现阻止 B 完成本轮测试的接口缺失。剩余事项为 A 对固定组合的独立设备计数、trace 开关、块锁及 fsck 复核，A 的 ABI 书面确认，以及 ABC 在 A 管理的独立集成分支签收。B 未合并 main，未修改 A/C 生产源码。模型限定为 model-ordered-512、单 hart、有序成功块写前缀与一次恢复中再次中断。

旧第八次审计保存在 Git 历史 `387bded:docs/phase4/integration/B_P4_C_INTEGRATION_AUDIT.md`，其中“缺少正式接口”的状态由本记录更新。
