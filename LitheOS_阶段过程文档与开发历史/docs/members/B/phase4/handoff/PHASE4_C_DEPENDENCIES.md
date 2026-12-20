# 致 C · 第四阶段文件与恢复交接

2026-12-18，B 基线 a9d4193。按分工 V2 第四、六至九节，契约 V1 §§7–16。请给出可联合编译的公共头、实现提交、模式配置、初盘与预期 SHA256，以及异常路径证据。B 不调用内部事务 API。

- F 指 dev-C-bc2-fs-fix，674e848e680448daefcd3b41f5c51ea7e877ea9e，功能提交 240fa96。
- J 指 dev-C-phase3，0703ffb344aeb196feaa7af469daeb16e23b98db。独立分支，不能假设已含 F 的修复。

|编号|接口|契约要求|提交|状态|现有实现|B 消费方式|未完成内容|验收标准|阻塞影响|
|---|---|---|---|---|---|---|---|---|---|
|C01|fs_disk.h、mkfs|§10，16 MiB、512 B、固定区域与 CRC|J|PARTIAL|include/shared/fs_disk.h、tools/mkfs/mkfs.py|scenarios.py 绑定 base SHA|提供带 /bin 的黄金盘、文件清单，确认 /probe 初始缺失|A4 检查结构与初态，内核挂载，重启不格式化|磁盘 init、INT08|
|C02|fs_mount、fs_lookup_dir、inode_get/put|§11，先恢复再挂载，成功返回目录新引用|F/J|PARTIAL|kernel/fs.c 的 fs_init、fs_root 借用、namei_at；J 调 replay|kernel/init.c、fd.c 获取根，chdir 先换后 put|明确 NULL cwd 解析绝对 /，稳定持有引用，失败不换 cwd|相对路径、末尾斜杠、非目录、fork/exit 回收|cwd 与全部挂载|
|C03|fs_open、fs_mkdir、fs_unlink|§7、11，cwd 加 const 路径，flags 与 out，失败负 errno|F|PARTIAL|include/kernel/fs.h 仍是 fs_open(char*,int) 返回指针，mkdir/unlink 单路径|syscall.c 先验路径与 FD|统一 O_CREATE/TRUNC、busy_refs、拒删目录；保留 F 路径修复|打开或 exec 忙返回 EBUSY，关闭后可删，目录 EISDIR|六负载及 INT11|
|C04|file_new_inode、file_get/put、file_read/write|§8，128 对象，最后引用关闭，offset 共享|F|PARTIAL|kernel/fs.c 的 file_table 使用 MAX_INODES=32，fs_fread/fwrite|B fd_get 增引用，锁外 put，dup/fork 共享|防溢出，普通文件 io_mutex → fs_lock，零长度无副作用|交替读取、独立打开、部分成功、ENFILE 与 EMFILE 区分|INT02/05/06/12|
|C05|file_stat、file_getdents|§7.2，stat 32 B，dirent 40 B，cap 按项|F|MISSING|fs_dir_foreach 只提供内部遍历|metadata 预验输出区、清预留字段|按槽推进跳空项，名称 NUL，类型及错误|目录普通读 EISDIR，非目录枚举 ENOTDIR，cap=0 不复制|ls、fstat|
|C06|file_new_console(uint32_t,struct file **)|§8，适配 A 原始输入与串口输出|F/J|MISSING|未见 Console 文件构造|B 初始化 FD0/1/2|确认 O_RDONLY/O_WRONLY 的 mode 语义，读可睡眠、允许短读|方向错误 EBADF，标准流可重定向，分配失败可回滚|交互 Shell|
|C07|file_new_pipe(struct pipe *,bool,struct file **)|§8，成功取得端点，失败不消费|F/J|MISSING|file_put 仅见 inode 后端|B pipe_create、pipe_read/write、pipe_end_close|分派两方向，最终 put 只关一次，不持普通文件互斥阻塞|dup/fork 关闭、满写、EOF、EPIPE、两端失败注入|INT09/10 真文件包装|
|C08|fs_exec_open、fs_pread、fs_exec_close|§11，busy 引用，按 inode 定点读|F|PARTIAL|旧 fs_pread(file,offset,dst,n)|disk_exec 需要 (inode,dst,n,off)，失败关闭|提供稳定句柄，不移动共享偏移|坏 ELF、读失败旧程序保留，加载中 unlink 忙|INT07、磁盘 Shell|
|C09|bread/brelse、bpin/bunpin、bdata/bnumber|§11、13，64 缓存，唯一实例、引用与 pin|J|PARTIAL|include/kernel/buf.h 为 NBUF=30，bread 返回指针，kernel/buf.c|B 提供 sleep/wakeup，观察写序|短索引锁与内容 mutex 分开，未提交禁止驱逐写回|16 pin 压力，资源不足 ENOMEM，不能等待自身 pin|隔离与回滚|
|C10|txn_begin/touch/abort|§12，1–16 不同块，修改前预留并保存前镜像|J|PARTIAL|journal_begin/log/abort，失效缓存，满槽 panic|B 注入负载并核对结果|补预留、内存 inode 和计数 undo、分片上界证明|日志满 ELOGFULL，磁盘满 ENOSPC，失败后正常写正确|INT12/13|
|C11|txn_commit、TX_BEGIN/COMMITTED/ABORT/CLEAN|§12、14，四处 fence，提交尝试后不得普通 abort|J|PARTIAL|kernel/journal.c 的 void journal_commit，缺统一事件|B 提供 b_active_op 并校验操作关联|按 reserve 和 txn_id 发事件，传写 phase，commit fence 后确认，清零 fence 后复用|故障停止服务并记录不确定性，reuse 22 步无旧记录混用|INT14/15/20|
|C12|fs_recover、RECOVERY_BEGIN/END|§12.4，完整校验后重放，清除块 2|J|PARTIAL|fs_init → journal_replay，逐项验后立即写，清 2–19，坏日志 -EINVAL|B 只调 fs_mount，恢复模式禁止 init|先验全部 payload 再安装，ECORRUPT、两屏障、缓存更新，发送状态、重放数、结果及游标|损坏最后一项也不得先改前面 home；每个二次前缀复原且 hash 一致|INT14–16|
|C13|fs_stats(struct fsstat_v1 *)|§7、14，80 B，启动以来计数|F/J|MISSING|未见 V1 统计生产端|B syscall 22 和 /bin/fsstat|填空间、inode、事务、重放、原始写和逻辑字节|同 boot 对照轨迹，跨 boot 不作差|存储观测|
|C14|no-log 策略与负载确认|§12、16，同布局同算法，按登记顺序直写|J|MISSING|未见可选择的对照策略|B 传 journal，按 OP_END 取完整状态|DIRECT_HOME，不写有效 commit，确认六场景每次小修改一事务|同一初盘和 ELF 的两模式记录真实前缀，反例按实际报告|公平对照|

## 实测、限制与需共同确认的边界

F 的 98 项是该分支记录的回归口径，本次没有把它计入 B 的 Host 测试。J 的 Makefile MODE=fs 实际链接 kernel/journal.c。B 在独立目录原样编译 J 并运行，J4 的 journal_commit_crash 和 journal_replay 在同一次启动中执行，J5 拒绝坏提交。QEMU 退出 0。A4 对原盘与运行后副本结构检查均为 0，semantic_checked=false。另对初盘执行六次带预期检查，均通过，仅覆盖 /probe 不存在。证据在同目录 provider.sh、provider.txt、c/、audit.txt、a/。

请先联合确认两点。其一，V1 dirent 字段自然对齐 4，B 现有 ABI 断言 4、大小 40，契约 §7.2 总述写 8，禁止单方改布局。其二，B 按 §7.3 每次最多送 2048 字节，C 持有 offset，需按未对齐位置控制每事务最多四块。若要求跨多次 file_write 对整个 syscall 预判 offset+n 的 EFBIG，现有接口不携带总长，须 B/C 共同冻结预检方案。六个固定负载不触及该上限。

复现及联合准入见同目录 PHASE4_ABC_JOINT_ACCEPTANCE.md。B 的 tests/b_contract 仅用于消费测试，不能作为 C 已交付的头文件。
