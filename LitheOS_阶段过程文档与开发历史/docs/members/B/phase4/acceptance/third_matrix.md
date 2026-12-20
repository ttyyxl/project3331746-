# 第三批起点（476271c）与计划
|编号|任务|责任方|依赖|当前状态|本轮计划|
|---|---|---|---|---|---|
|1|进程、IPC 与计数|B|第三阶段|PARTIAL|复现 124，验证回收与空闲唤醒后主动退出|
|2|模式、场景、argv、OP 对|B|启动配置|MISSING|编译期入口及运行期配置消费者，保留失败返回|
|3|原始采集与前缀|B|A4|COMPLETE|补自动终盘校验|
|4|批测/二次/报告|B|3|PARTIAL|验证输入盘、逐例结果、再启动一致性和失败分母|
|5|V1 syscall|B|§8/11|PARTIAL|补目录、状态、exec 与引用测试|
|6|fw_cfg、串行事件及 fsck|A|A4|PARTIAL|复核提供者，不自建传输|
|7|文件服务及恢复|C|dev-C-phase3|PARTIAL|复核声明和事务边界|
|8|真实 INT14–16|ABC 联合|2–7|BLOCKED|统一内核后执行|

## 第三批验收

两份正式文件已逐段复核。分工 V2 第四、六至十一节对应 D8–11。契约 V1 第 1–5 节限定平台和所有权，6–8 为进程、ABI 和 FD，9–13 约束块模型、文件生命周期和事务，14–16 为事件、检查器和结果，17–21 对照交接、验收和构建。沿用用户给定阶段编号。COW 未达启动条件。第三阶段联合验收独立保留。

|编号|责任方|独立结论|证据与限制|
|---|---|---|---|
|1|B|COMPLETE|INT04/10，verified/idle1 和 idle2。INT09 用 Host Linux 真实进程和文件描述符，磁盘 Shell 待联调|
|2|B|COMPLETE|编译期选择、运行期配置消费者、用户 argv、OP 生产和回收后结束。verified/create、mkdir 验证错误返回，Host 检查成功、失败和禁止重复|
|3|B|COMPLETE|INT17/19 裸块 12 个写、13 张盘，probe/ 与 probe.txt。实际终盘比较独立于录制的 SHA|
|4|B|COMPLETE|驱动本身通过 Host 合成事件和 A4 真 fsck。negative/ 保留三次实际拒绝与二次阻塞。未证实 C 恢复|
|5|B|PARTIAL|消费者、磁盘启动 ELF、编译及 Host 引用测试通过。真实 V1 运行和 INT02/05–09/11–12 的 C 部分 BLOCKED|
|6|A|PARTIAL|cf309c6ab4f5bfb1660c2645d1c89db3cd97e828 的 trace.h 只有启动 ID 和块级输出。fsck CLI 可运行|
|7|C|PARTIAL|0703ffb344aeb196feaa7af469daeb16e23b98db 提供 journal 和旧 fs_open(char *,int)，缺正式 cwd、exec、file、统计及 TX 事件组合|
|8|ABC 联合|BLOCKED|INT01/13–16/20 的统一内核、无日志对照、实际恢复和二次幂等 NOT RUN。INT18 本批仅注入位图错误。INT03 沿用独立基线，未做联合复测|

## 启动与边界

- 默认构建不开 OP。独立试验用 MODE=phase3 B_WORKLOAD=create 等六个固定名称。B_PROBE 输出诊断，不产生伪 V1 串口。user/crash_workload.c 只操作 /probe。重开的 open 和 close 不属于修改步骤。一次 syscall 的实际返回只记录一次，整个 write 可包含多笔 C 事务。当前六场景按一次修改一笔事务核对，不接受未知负载。无日志用 OP_END，日志用通过事务关联与 fence 校验的 commit 块写索引，逐段决定完整状态。
- 联合构建入口为 MODE=phase3 B_FS_V1=1 B_WORKLOAD=runtime。A 读取 opt/litheos 下的 mode、scenario、journal、run_id、boot_id。平台启动在 init_boot_start 前调用 kernel/workload.h 的 B 私有 b_configure，提供只读配置、写计数、同步事件接收和结束回调。A 统一包装 schema、seq、run_id、boot_id 和串口，OP_BEGIN 消费 op_id、op、path、length，OP_END 消费 op_id、return_value、after_write_index。C 可在 TX_BEGIN 使用 b_active_op()。journal 的实际策略由 C 选择。B 不写 C 的事务状态。配置未交付时拒绝启动。此拼接点尚未联合确认。
- V1 在 block_init 和缓存初始化后调用 fs_mount，失败停机。recovery-only 直接结束，不创建 INIT。普通 V1 先加载小型引导 ELF，在 U 态 exec /bin/init，进入磁盘 Shell。需 C 确认绝对根路径 fs_lookup_dir(NULL,"/",...) 返回一份引用，console 的 mode 使用 O_RDONLY/O_WRONLY。声明夹具只用于编译。B 不调整共享结构布局。
- exec 在可睡眠互斥锁保护下共用一个最大 69632 字节缓冲，按实际剩余长度 pread，释放 busy 引用，再由既有 ELF 核心复制参数并提交。失败保留旧映射，成功不访问旧 trapframe。cwd 查找成功后换引用。getdents 预检完整输出区、按最多 64 槽分配一页、清预留字段，文件操作在 FD 自旋锁外。控制台构造失败由 init 回滚已有表项。
- 初次与二次均使用独立副本。第二次从父 input.img 重建，先比对父终盘、再比对每个二次终盘 SHA256，同时要求结构和语义均通过。不一致判失败。仅限有序 512 字节模型。负向测试中裸探针退出 0 也必须拒绝。不能根据 QEMU 退出码单独判恢复正确。

## 进程教学实验更新

以第三批代码提交为复现版本，前置知识为 RR、上下文切换和 zombie。运行 targets.sh，观察 sleep 后再调度、wait 与管道关闭。旧 runtime.sh 见 before.txt，timeout 主动 SIGTERM，脚本又接受 124。新 finish.py 经两次回收、无可调度进程、WFI 返回、零存活 PCB 和页基线检查后发 QMP quit。QMP SHUTDOWN 明确 host-qmp-quit。若缺少最后的 idle-resumed，即使前面有 PASS 也不能通过。为何要等 WFI 返回？它验证调度器能继续处理空闲中断，排除最后一行输出之后卡死。此实验不测长期稳定性或真实硬件性能。

所有原始日志见本目录。失败盘本地保留在 build/b43negative，使用 reject.sh 重建，仓库只保存哈希和运行证据。Host 夹具的临时盘自动释放。代码增量来自项目基线及 Codex 辅助，A4 和 C 分支未合并。未修改公共 UAPI、磁盘布局或 A/C 实现。
