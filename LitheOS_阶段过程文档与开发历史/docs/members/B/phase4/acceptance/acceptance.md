# 第四阶段 B 验收与交接
> 最新复核见 [第五批状态和交接](PHASE4_B_FINAL_STATUS.md)。前次记录见 [第四批矩阵](fourth_matrix.md)。
> 本文为前两批快照。第三批状态、依赖和复测见 [第三批验收](third_matrix.md)。

以 e0576e1 为基线，按分工 D8–11 和接口 V1 §§6–8、12–16、19 评估。未合并 A/C，第三阶段 ABC 联验另列。计划见 plan.md。使用 Ubuntu 22.04.5、GCC 10.2.0、QEMU 6.2.0、OpenSBI v0.9，单 hart 128 MiB virt。原始输出与脚本在本目录。所有复现从新检出开始，已有实验目录禁止复用。

|编号|责任方|状态|依据和剩余条件|
|---|---|---|---|
|P0-1|A|PARTIAL|cf309c6 裸块输出、检查器实测，锁与 pin 未核验|
|P0-2|C|PARTIAL|0703ffb 有 journal，事务事件、重放与异常边界 NOT_VERIFIED|
|P0-3|B|COMPLETE|裸块采集及重建，retest.txt 和 retest/，不涵盖文件事务|
|P0-4|B|PARTIAL|逐盘隔离、哈希、限时回收、A4 检查器 CLI、双模式与拒绝错误启动已测，真实恢复 NOT RUN|
|P1-5|B|PARTIAL|六种负载、二次枚举、报告，Host 与负向启动通过，真实二次写未测|
|P1-6|B|PARTIAL|调度、IPC 真机模拟通过；重定向仅 Host，待磁盘 Shell|
|P0-7|ABC 联合|BLOCKED|缺统一启动、事务标记和 V1 服务|
|P2-8|B|PARTIAL|进程计数与每例耗时、恢复写数字段可用，无真实恢复成本对照|

## 过程与实验

基线已有 PCB、RR、fork/wait、ELF、用户包装、FD、Pipe 和前台执行。复用 INIT 中三子进程忙循环，按 uptime 至少 7 tick，检查每个任务有用户时间且至少两次调度，再错开睡眠、按 PID 回收。验证构建在退出时持表锁仅累计标量，释放锁后打印，不保留退休对象。runtime2.txt 和 runtime3.txt 的两次退出数均 44、累计切换均 71、用户 tick 为 56/53、多次获调度且有用户 tick 的进程数为 7/8、回收后均 28038 页。包含 INIT、容量和孤儿实验，不能解释成单个工作任务性能。未控制宿主负载，不能推断硬件性能。两次均在 PASS 后外部停驻超时 124。runtime.py 独立检查串口和计数。管道验证空读、满写、唤醒、EOF、EPIPE、引用和回收。Linux 前台测试覆盖真实管道及重定向，不能外推至磁盘 Shell。

教学复现使用第二次上传代码版本，先理解进程状态、时间片和端点引用。运行 bash docs/phase4/runtime.sh 保存输出，再用 python3 tools/crash/runtime.py 加输出路径检查。观察 B4 exits 和 post-reap。失败示例见 check.txt，Host 不执行用户态抢占任务。为什么切换次数大于退出数？一个进程可因抢占和睡眠反复进入运行态。为什么读端可能一直等不到 EOF？另一个进程仍持有写端引用。

Host 见 verified.txt，9 个轨迹和批测用例、6 个生命周期与 IPC、6 个 syscall 和 FD、1 个前台测试，全过。超时注入和恢复前缀使用合成测试输入。scenarios.sh 独立运行 6 个 Linux 文件场景，逐项核对存在性、类型、长度和 SHA256；另用 A4 base_image 与真实 fsck 校验初态，fsck.json 的 semantic_checked 和 semantic_ok 均真。workload.elf 仅编译。场景从无 /probe 开始，创建与写分开，覆盖重新打开，追加从偏移 511 写两字节，删除前关闭，复用追加 20 次。每个修改操作预计一笔事务，create 的返回按非负 FD 验证。log 用 LOG_COMMIT 写序及 TX_COMMITTED 确认，no-log 在 OP_END 边界收紧整态。若实际分片不同必须另给前缀，禁止套用。

原始块探针 QEMU 写穿透，12 次成功写，0–12 共 13 张独立盘，首尾 cmp 通过。裸盘版本 0 不可计入 V1。negative/ 为错误恢复内核实测，退出 0 仍判 TRACE_INVALID，未调用检查器。guard.txt 的两次模式启动均版本错误，summary.json 为两次前置阻塞，恢复分母为零。build/b4/negative 和 guard 保留失败盘；复现脚本使用 A4 夹具重建。恢复中再崩溃从对应 input.img 开始，枚举 0..R，沿用父例独立期望。test_crash_recovery.py 验证首块保留与末块覆盖。模型不模拟真实断电。

## A 依赖

A4 drivers/trace.c 当前写入 NONE 和 txn_id 0，include/kernel/trace.h 只有启动期接口。需要运行期串行发事件、统一 seq、OP 输出入口、fw_cfg mode/scenario/journal 读取和 recovery-only 停驻。run_id、boot_id 已实测。A4 检查器通过 --fsck 外部路径使用，未拷入生产树。

## C 依赖

dev-C-phase3 的 fs_open、fs_mkdir、fs_unlink 参数与 §11 不同。需 cwd 感知的 V1 头文件与实现、file 生命周期、fs_stats、事务关联、恢复事件和无日志对照。B_FS_V1=1 选择 V1 消费者，V1_PROVIDER_SOURCES 留给联合构建。检查 FD 容量时仅短持锁，单线程私有表前提下再调用 FS，安装失败归还引用。make b4-consumer 只使用声明验证编译，禁止当作链接通过。默认路径保持原行为。

## 联调入口及未完成项

统一内核须在 workload 模式执行 workload.elf 并传场景名到 argv[1]。B 尚需接通测试启动和 OP_BEGIN/END 生产端，A 的输出协议与 C 的实际事务边界缺失。禁止自行占用 UAPI 或拼接 A 的事件流。磁盘 exec、FS 统计、目录修改与重定向仍缺提供方联调。尚无恢复正确率、写放大、故障恢复幂等或容量结论。独立完整交付和 ABC 验收均未通过。

以下命令为待联调入口，NOT RUN。每次用新 OUT。测试盘需满足相同初态，可通过 scenarios.py --base BASE --out SPEC 重新绑定，suite 增加 --spec SPEC。每个前缀需要多个 16 MiB 副本，先核对可用空间。

```sh
python3 tools/crash/suite.py --base BASE --kernel KERNEL --fsck build/a4/tools/fsck/main.py --out OUT
make report RUN=OUT OUT=REPORT
```

单项使用 capture.py、rebuild.py、run.py、recovery_again.py、report.py 的 --help。脚本拒绝已有输出目录，不提供 resume。退出 0 表示请求通过，1 表示失败，2 表示环境或参数错误。未独立复测第三阶段全套。
