# 第四批复核与验收边界

2026-12-18，基线 6ca4f06。按分工 D8–11、契约 V1 §§6–16、19 对照第三批矩阵。GitHub 两次核对使用
`git ls-remote --heads origin A4 feat/a-p3-uart-rx dev-C-bc2-fs-fix dev-C-phase3 dev-B-phase4`。按提交查看源码，各分支单独评估，未合并。

|责任|接口与证据|状态与下一步|
|---|---|---|
|B|调度、回收、IPC。serial.txt、pipe.txt|PASS。测试包装器覆盖双端分配及 copyout 回滚，尚无 C 文件对象实测|
|B|六场景 argv、配置消费、OP_BEGIN / OP_END、失败返回。verified-host.txt、上批 third/verified 下的 create、mkdir|Host 与上批错误启动有证据。OP 只关联操作，不判定事务提交。完整串流 BLOCKED|
|B|裸块记录、前缀与批量驱动。上批 third/probe，本批 reject.txt、verified-host.txt|裸块及工具通过。恢复成功、重复恢复一致性均无真实样本|
|B|V1 cwd、打开、读写、关闭、目录、exec 和引用释放。third/check.sh、pipe.sh|消费者编译与 Host 注入 PASS。测试头只约束签名，未链接完整 C|
|A|feat/a-p3-uart-rx 721d7627804b32cfb46fc696f6e4e2633ba027a4，kernel/uart_rx.c、docs/handoff/A_P3_UART_RX_CANDIDATE.md|已有 uart_read、IRQ、睡眠唤醒。256 字节队列，可短读。本批隔离测试 PASS。原始字节无行编辑及 EOF 语义|
|A|A4 cf309c6ab4f5bfb1660c2645d1c89db3cd97e828，trace.h、tools/fsck|裸块和 Host 检查器已用。待 mode/scenario/journal 读取及统一 seq 与运行期事件输出。B 已写 fw_cfg 参数，未验证真实选择与操作事件排序|
|C|dev-C-bc2-fs-fix 674e848e680448daefcd3b41f5c51ea7e877ea9e，含 240fa96 路径及 pread 故障改动|仍见 fs_init、fs_open(char*,int)、单路径 mkdir/unlink、按 file 预读。待 fs_mount、fs_lookup_dir、cwd 版 open/mkdir/unlink、file_stat/getdents、fs_stats 与 fs_exec_open/inode 版 fs_pread/fs_exec_close 联接。根目录 NULL cwd 约定待确认|
|C|file_new_console、file_new_pipe、file_get/put 最后引用|待真实端点、控制台模式 O_RDONLY/O_WRONLY 确认及磁盘 Shell 联测。B 已提供 pipe_create 和回滚|
|C|dev-C-phase3 0703ffb344aeb196feaa7af469daeb16e23b98db 的 journal_replay、begin/commit/abort|已有旧实现，待 V1 事务、提交点、恢复事件及 recovery-only 启动组合。未改磁盘或日志|
|ABC|INT14–16|BLOCKED。统一内核执行六场景两模式所有写前缀，log 对每次恢复的全部写前缀再启动，核对 fsck、允许状态和终盘 SHA。保留失败、未执行分母|

报告变更：cases.csv 首列 source，summary.json 中 fixtures 与真实 counts 隔离。新 suite 预写 plan.json，逐场景检查退出与父切点记录。单独报告无计划的旧目录只能审计现存清单。负例目录未上传镜像，正例复核必须保留原盘与恢复盘。证据完整性检查不提供密码学来源认证。
