# A 启动配置固定版本审查

首次 fetch 时 25f579f 不在对象库（base.txt，两条命令退出 128）。执行期间 A 推送 feat/a-p4-runtime-trace，后续 fetch 已取得 25f579fb07c5f44dfaba587d97a8d7fac77cd60e 和其子提交 79e07d89f9e3cbd5a7bcf2c3cf8e703ab3d415ec。按实际源码及 docs/handoff/A_P4_BOOT_CONFIG_CANDIDATE.md、A_P4_RUNTIME_TRACE_CANDIDATE.md 审查。**已推送的候选可用于固定版本 A/B 接入**。默认内核启动分发尚待 A 确认。

## 解析和消费

A 的 include/kernel/boot_config.h 定义五个 char[64] 和 unsigned configured。drivers/boot_config.c 的 int boot_config_read(struct boot_config *out) 必须在设备 I/O 前、SIE 与 sie 全关、裸地址或已映射 fw_cfg 页时调用一次。失败不改变输出。NULL 或格式错误为 -EINVAL，错误中断环境 -EPERM，非 QEMU 签名 -ENOTSUP。目录最多 256 项，名字 56 字节内必须终止，项目键不允许重复、未知或共享选择器，选择器至少 0x20。无项目键返回 normal、configured=0，其余字段空；出现任一项目键则五项必须齐全。值为 1–63 字节 ASCII 字母数字及 _ - .，拒绝内嵌 NUL、换行及超长。

|opt/litheos/ 键|A 值域|B 消费|
|---|---|---|
|run_id、boot_id|标识符|传给会话所有者的 trace_begin，主机按两者校验|
|mode|normal、workload、recovery-only|normal 返回普通启动路由，后两者安装 b_launch，恢复专用不启动 INIT|
|scenario|create、overwrite、append、mkdir、unlink、reuse、block-probe|前六个安装 argv。block-probe 是版本 0 裸块入口，B 文件负载路由返回 -ENOTSUP|
|journal|log、no-log|校验并保留，不替代策略分发|

没有独立 workload 名、切点或其他数字字段。切点由主机按完成写前缀重建并选择磁盘，不能新增 fw_cfg 键。默认 normal 由 A 决定，B 不推测缺失日志模式。B 私有 b_read_boot 调用 A 实现，若已由 A 读取则只用 b_accept_boot 接受 A 成功输出，二者不能重复调用。负值停止，0 交回普通路径，1 表示配置已安装，仍要检查启动前置条件。

## 实测

同一 A 解析 ELF SHA256 6413c02231f050735fc4b719c99ea5d708e5fb047de9386c9d73fa2f5ac1cf20；同一 A/B 诊断 ELF SHA256 70e5593d7fb52d5f20ecdcf2215935e2ffd9653c7bff96b66c5ba4e3cc02557b。两轮各 42 次独立 QEMU，每轮每例复算 ELF 哈希。A 归档的 config-smoke 两例加 config-matrix 四十例，直接传原文件字节，未执行归档命令。两轮均按预期接受 28、拒绝 14。A/B 接受集合分为 normal 2、旧裸块 1、负载 13、恢复专用 12。normal 只验证分流，普通系统实测另列。见 parser.txt、combined.txt、raw/parser、raw/boots。

A 的 Host 14 项和三份事件程序见 provider2.txt。Host 替代的是传输或硬件环境。错误 IRQ 返回路径本轮只读源码。未把解析成功作为磁盘、事务或恢复成功。
