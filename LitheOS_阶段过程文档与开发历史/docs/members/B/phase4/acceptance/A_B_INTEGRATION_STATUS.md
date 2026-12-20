# 第四阶段第六批 A/B 验收

B 基线 917b504，A 最后一次核对 feat/a-p4-runtime-trace@79e07d8。验收口径仅限 A/B 独立目标。原始日志在同目录，完整命令见 [第六次过程记录](../development/成员B第4阶段第6次上传过程记录.md)。

|项目|状态|证据与结论|
|---|---|---|
|B 接口|UNCHANGED|[接口审计](B_WORKLOAD_INTERFACE_AUDIT.md)。原头文件未改，启动和生命周期保护增强|
|A04|隔离接入 PASS|[配置审计](A_CONFIGURATION_AUDIT.md)。A 解析与 A/B 组合各 42 次，两个目标各固定单 ELF，不能合称同一个 ELF 84 次|
|A05|OP 接入 PASS|[适配方案](../handoff/B_A05_A06_ADAPTER_PLAN.md)。13 组真实失败 syscall 只有一对 OP，返回 -38。写游标非零为 Host 注入，非真实文件写|
|A06|部分验证|12 次上下文裸块写与终盘一致。编码和错误消费通过，实际运行期块请求和恢复 BLOCKED|
|启动拒绝|PASS|gate.txt 的两个独立诊断均未发布 INIT。combined.txt 中 12 组恢复专用只收尾，不启动用户态，零次真实恢复|
|阶段内回归|PASS|retest.txt 的 phase3、缺配置拒绝、B_VERIFY 两次、create 和 mkdir 均核对终态与 QMP。缺配置为故意触发的启动诊断|
|UART 与 user_bytes|隔离接入 PASS|ab.txt 中 6 次输入、45 次退出、0 丢失；用户程序验证堆增减 4097 字节对应 8192 映射字节、fork 后各自收缩、wait 回收。exec.txt 中 4 次替换核对快照。未启用 B4_A_USER_BYTES 时仍保留旧 PCB 值|
|normal|构建 PASS，运行 FAIL|check.txt 与 base-normal.txt。两次 QEMU 退出 0，用户态均 126，测试脚本 1。user/init.c 的孤儿检查 120+6，kernel/proc.c 的 PID 1 收养受 B_PHASE3 限制。control.txt 仅增加该宏后通过。未改变 normal 的默认行为，非配置解析失败|

启动时序为先读一次合法配置，normal 交普通入口，block-probe 交旧裸块目标。B 文件负载先安装参数再检查启动条件。普通生产 workload 只有具备正式提供端且前置条件成功后才能发布。当前隔离测试通过 B_PROBE 只验证无磁盘时真实错误。recovery-only 遇到未交付的权威恢复门禁时返回 -ENOSYS，不启动 INIT，不声明成功。默认目标不包含测试包装。A/B 测试包装只证明可接入，不能替代正式运行期调用链。

**本次允许范围内已识别且可独立推进的剩余任务为 0**。正式启动分发、运行期串行化及恢复门禁到位后，B 还需在统一内核去除测试包装并验收。[致 A 的交接表](../handoff/A_DEPENDENCIES_REMAINING.md)。normal 原有孤儿回收问题单列，未纳入本轮改动。未修改第三阶段工作区和 Console。

C 侧第四阶段接口尚未纳入本轮审查，后续单独启动 C 审查及联合集成。
