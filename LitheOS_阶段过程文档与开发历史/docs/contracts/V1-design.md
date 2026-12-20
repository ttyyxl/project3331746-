# LitheOS 完整接口契约与依赖关系 V1.0

日期：2026-12-07。适用：OS 原理赛道“从0到1实现内核”，三人15天优化分工。

本文件是建议采用的开发基线，未审查实际仓库，不表示接口已实现。A 负责架构/内存/设备/独立检查器；B 负责进程/用户态/管道/实验驱动；C 负责文件系统/事务/恢复。下述参数与 API 为本项目设计决定，不是赛事规定。与之前方案不够具体之处，以本契约为建议基线；实际采用时记录首次基线 commit。

“必须”是跨模块约束；“内部”表示实现方可改变；“扩展”不属于 V1 必交。所有代码声明均为待落地的接口，不是现成库。公共头文件位置是建议仓库相对路径。

## 1. 范围、负责人和交付边界

| 模块 ID | 实现负责人 | 公共头文件/产物 | 消费方 | 必须负责的边界 |
|---|---|---|---|---|
| A01 | A | include/kernel/platform.h、arch.h | B/C | 启动、S 模式、trap 汇编、timer、PLIC、串口底层 |
| A02 | A | mm.h、uaccess.h | B | 页、地址空间、用户地址验证、复制、销毁、堆调整 |
| A03 | A | block.h、trace.h | C/B | virtio 块 I/O、能力查询、真实 flush 或明确的模型屏障、写轨迹 |
| A04 | A | tools/fsck 及检查报告格式 | B/C | 独立解析磁盘、结构检查、损坏镜像自测 |
| B01 | B | proc.h、sync.h | A/C | PCB、调度、上下文、sleep/wakeup、锁、退出回收 |
| B02 | B | include/uapi/syscall.h、abi.h；syscall.h | A/C/user | syscall 编号、用户 ABI、参数复制、用户库 |
| B03 | B | exec.h；user/init、sh、命令 | A/C | ELF、fork/exec、Shell、管道/重定向 |
| B04 | B | pipe.h；tools/crash；tests/runner | C/A | 管道端点语义、切点重建、重启、超时、结果汇总 |
| C01 | C | include/shared/fs_disk.h；tools/mkfs | A/B | 磁盘布局、格式版本、初始镜像和黄金样本 |
| C02 | C | buf.h、fs.h、file.h | B/A | 缓存、路径、文件对象、目录、FD 后端 |
| C03 | C | txn.h、recovery.h | A/B | 事务、回滚、提交、恢复、事务观测 |
| 全员 | 各自填写，轮值集成 | docs/contracts、devlog、contributions | 全员 | 接口修改、来源、已完成状态和阶段验收 |

公共接口只允许一个定义。禁止在三个目录各放一个不同的 struct proc、errno 或磁盘结构。公共布局改动必须同步消费者；模块内部结构不通过跨模块直接字段访问耦合。

## 2. 平台、构建和固定参数

| 项目 | V1 基线 | 修改影响 |
|---|---|---|
| 处理器 | RV64，单 hart，整数/原子指令可用；内核不使用浮点 | 多核不属于 V1 |
| 运行平台 | QEMU virt；OpenSBI 引导至 S 模式；用户为 U 模式 | 不混用自制 M 模式 timer 与 SBI timer 路线 |
| 内存配置 | 固定128MiB，物理区间 [0x80000000,0x88000000) | A 检查 DTB/启动环境是否一致，不一致停机报错 |
| 内核装载 | 0x80200000；实际 kernel_end 由链接器导出 | 分配器排除固件、内核、设备和保留区 |
| 页表 | Sv39，页4096字节；用户低地址空间 | 页表与用户指针遵守同一布局 |
| 用户范围 | [0x1000,0x40000000)；地址0不映射 | 所有加法先检查溢出 |
| 用户栈 | 栈顶0x40000000；4页栈；紧邻下方1页 guard | 堆不得进入 guard；不做自动栈增长 |
| trap 公用页 | trampoline VA=0x3ffffff000；trapframe VA=0x3fffffe000 | 不在用户可访问范围；PTE_U=0；每进程独立 trapframe |
| 内核映射 | RAM/设备的明确映射；每进程页表中映射 trampoline 与自己的 trapframe | 切换 satp 的汇编只使用两侧均可访问内容 |
| 定时器 | SBI timer；tick=10ms；用户态 tick 可抢占 | 内核态仅记录事件，返回用户前处理延迟调度 |
| 默认调度 | RR，每次用户 tick 允许让出；不承诺实时性 | 统计规则见第6节 |
| 串口 | UART0=0x10000000；输出轮询；输入由中断加入环形缓冲 | 输入不足时进程睡眠；中断不执行文件系统逻辑 |
| 块设备 | 固定一个512字节 sector 的 virtio-blk；单请求在途 | A 负责发现/验证目标设备与配置，而非假定任意 virtio 地址均正确 |
| 磁盘镜像 | 32768个512字节块，16MiB，raw | 扇区/FS块同为512，避免模型中的原子单位歧义 |
| 数量上限 | NPROC=32、NOFILE=16/进程、NFILE=128、NBUF=64 | 分配失败返回错误，不覆盖活跃对象 |
| 其他上限 | PATH_MAX=128含NUL；NAME_MAX=27字节；MAXARG=16；全部参数最多2048字节 | 名称按字节处理，不按中文字符计数 |

构建工具版本、编译参数、OpenSBI、QEMU 版本和 virtio transport 参数写入 toolchain.lock/README。第1天选定经过启动验证的一组版本，不在本契约捏造已验证版本号。内核采用 freestanding C 与少量汇编，禁止意外链接宿主 libc；用户程序 ELF64 little-endian、RISC-V、静态 ET_EXEC、无动态链接、无浮点 ABI。

A 的 crt/链接脚本初始化 BSS、栈、gp 等架构状态；用户 crt0 初始化用户 gp 后调用 main，main 返回后调用 exit。不能只在 C 代码中假定 gp 已正确。

## 3. 公共类型、错误码和返回约定

公共基础类型使用 stdint.h 等等宽类型，地址为 uint64_t，长度 size_t 为64位；ssize_t 为 int64_t；pid_t 为 int32_t；blkno_t 为 uint32_t。bool 不写入磁盘或用户持久 ABI。

内核返回：0表示仅状态成功；非负数为有效值/字节数；负数为 `-E*`。用户库 V1 直接返回该负值，不额外实现全局 errno，不声称兼容 Linux ABI。void 函数仅用于不可能正常失败的内部操作；致命内部不变量失败可 panic，用户输入错误不可 panic。

| 错误 | 值 | 语义 |
|---|---:|---|
| EPERM | 1 | 禁止的操作 |
| ENOENT | 2 | 路径不存在 |
| EIO | 5 | 设备或持久化失败 |
| ENOEXEC | 8 | ELF 不支持或损坏 |
| EBADF | 9 | FD不存在/访问方向错误 |
| ECHILD | 10 | 没有可等待子进程 |
| EAGAIN | 11 | 进程表等临时资源不足 |
| ENOMEM | 12 | 内存不足 |
| EFAULT | 14 | 用户地址无效或权限错误 |
| EBUSY | 16 | 忙，例如删除仍被打开的普通文件 |
| EEXIST | 17 | 对象已存在 |
| ENOTDIR | 20 | 路径中间分量不是目录 |
| EISDIR | 21 | 对目录执行普通写等操作 |
| EINVAL | 22 | 参数/标志/范围不合法 |
| ENFILE | 23 | 全局文件对象耗尽 |
| EMFILE | 24 | 当前进程 FD 耗尽 |
| EFBIG | 27 | 超出文件大小限制 |
| ENOSPC | 28 | 磁盘块或 inode 耗尽 |
| EPIPE | 32 | 管道没有读者；V1 无信号机制 |
| ENAMETOOLONG | 36 | 路径/名称过长 |
| ENOSYS | 38 | syscall 未提供 |
| ENOTEMPTY | 39 | 目录非空 |
| EOVERFLOW | 75 | 整数/序列号超出表示范围 |
| ENOTSUP | 95 | 不支持该能力，如真实 flush |
| ETIMEDOUT | 110 | 可恢复上下文中的设备/测试超时 |
| ECORRUPT | 200 | 本项目自定义：磁盘或日志结构损坏 |
| ELOGFULL | 201 | 本项目自定义：当前操作超过单事务容量 |

上述编号固定在 include/uapi/errno.h，主机工具可读取定义或生成映射，禁止自行重新编号。未实现接口必须明确返回 ENOSYS/ENOTSUP 并标明状态，禁止空函数返回0。

## 4. 启动与依赖图

```mermaid
flowchart TD
    Boot["固件与内核入口 A"] --> MM["内存与页表 A"]
    MM --> Proc["进程与同步 B"]
    MM --> IRQ["trap 与设备 A"]
    Proc --> IRQ
    IRQ --> FS["缓存与文件系统 C"]
    FS --> Rec["恢复与挂载 C"]
    Rec --> User["init、ELF 与 Shell B"]
    Proc --> User
    FS --> Check["独立 fsck A"]
    IRQ --> Trace["轨迹与故障工具 B"]
    Rec --> Trace
    Check --> Test["恢复验证与报告"]
    Trace --> Test
```

图中箭头表示前置能力，不表示每个内部函数都能跨层随意调用。内存和同步的早期循环依赖通过“启动阶段无并发”打破：启动页分配器先在关中断状态初始化，再启用 B 的完整锁；A 不等待完整调度器才输出或分配首批页。

固定启动顺序：

1. A：固件入口、启动栈、BSS、串口早期输出；验证 hart=0、内存及设备配置。
2. A：早期页分配、内核页表、trap 向量；B：锁/进程表与 scheduler 上下文初始化。
3. A：timer/PLIC/virtio 初始化，仍可轮询完成块 I/O；C：缓存初始化。
4. C：读取 superblock、校验布局、恢复日志；恢复失败停在诊断模式，不启动普通用户程序。
5. C：挂载，建立 root inode；B/C：建立控制台文件对象、init 的 FD0/1/2。
6. B：创建 init，加载 /bin/init；A 开启所需中断，B 进入 scheduler。
7. init 创建/等待 Shell；Shell 读取命令、fork/exec/wait。

恢复前不得让普通文件请求运行。启动恢复使用块驱动轮询路径，不依赖尚未调度的进程。运行期若使用块完成中断，改用 sleep/wakeup；两条路径的磁盘格式和 I/O 结果必须一致。

## 5. A：架构、内存与用户访问契约

### 5.1 公共接口

```c
// mm.h：aspace 内部结构由 A 私有，B 仅持有指针。
struct aspace;
void *page_alloc(void);                  // 零填充页，失败 NULL
void page_free(void *page);              // 只接收 A 分配且仍归调用者的页
int as_create(struct aspace **out);      // 失败 *out=NULL
int as_clone(struct aspace *src, struct aspace **out);
void as_destroy(struct aspace *as);
int as_map_zero(struct aspace *as, uint64_t va, size_t len, uint32_t perm);
int as_unmap(struct aspace *as, uint64_t va, size_t len);
int as_resize_heap(struct aspace *as, int64_t delta, uint64_t *old_brk);
uint64_t as_satp(const struct aspace *as);
int uaccess_check(struct aspace *as, uint64_t uva, size_t len,
                  uint32_t access);     // U_READ/U_WRITE/U_EXEC
int copyin(struct aspace *as, void *dst, uint64_t src, size_t len);
int copyout(struct aspace *as, uint64_t dst, const void *src, size_t len);
int copyinstr(struct aspace *as, char *dst, uint64_t src, size_t cap);
void mem_stats(struct meminfo_v1 *out);

// arch.h：均仅在规定上下文调用。
void arch_set_timer(uint64_t deadline);
void arch_tlb_flush(void);
void arch_context_switch(struct context *old, struct context *next);
void arch_user_return(struct proc *p);    // 不返回普通调用路径
```

`perm` 使用项目级 U_READ=1、U_WRITE=2、U_EXEC=4，不直接向 B 暴露 PTE 位。A 拒绝 W+X 映射，RISC-V 可写页同时具备读权限。len=0 的 copy/check 不解引用地址；非零长度检查加法溢出、用户上限、每页映射与 PTE_U/访问权限。

as_map_zero 要求页对齐，全部成功或原状回滚；as_unmap 要求页对齐、范围合法，先验证全部页再修改。as_clone V1 深复制用户页，保留只读/执行权限，另建页表与 trapframe；失败释放所有子资源且不影响父进程。trampoline 代码页是共享内核资产，as_destroy 不释放它；trapframe 页归该 aspace，B 借用其映射指针。

copyin/copyout 在复制前完成整个范围的映射权限校验；校验失败不复制。copyinstr 逐页查找 NUL：cap含终止符，找到则返回0；地址错误 EFAULT；cap内未找到 NUL 返回 ENAMETOOLONG。字符串失败时目的缓冲内容不可使用。

uaccess_check 不应有分配页、调度或磁盘副作用。V1 每进程只有一个线程，不允许运行中被另一线程修改页表；用户映射在 syscall 操作期间保持稳定。若以后加入多线程或 COW，必须重新审视“预校验后 copyout 不会失败”的前提。

sbrk 的 delta 字节有符号；成功返回旧 brk，增长区映射零页，收缩释放不再覆盖有效堆的整页，部分页仍保留。失败不得移动 brk。heap_start 取 ELF 数据末尾向上页对齐；heap_end 上界是栈 guard 起点。

### 5.2 trapframe 与上下文布局

由 B 定义共享 C 结构，A 编写汇编偏移并生成/静态断言核对。trapframe 使用以下固定字段顺序，每字段 uint64_t：

```c
struct trapframe {
    uint64_t kernel_satp, kernel_sp, kernel_trap, kernel_hartid;
    uint64_t epc;
    uint64_t ra, sp, gp, tp;
    uint64_t t0, t1, t2, s0, s1;
    uint64_t a0, a1, a2, a3, a4, a5, a6, a7;
    uint64_t s2, s3, s4, s5, s6, s7, s8, s9, s10, s11;
    uint64_t t3, t4, t5, t6;
}; // 36个uint64_t，288字节；禁止打包为非8字节对齐
struct context {
    uint64_t ra, sp, s0, s1, s2, s3, s4, s5;
    uint64_t s6, s7, s8, s9, s10, s11;
}; // 112字节
```

trapframe 不接受用户控制的 kernel_* 字段；sstatus 等特权状态由 A 在返回路径构造，保证 SPP=U 等约束，不能从用户可写内存直接恢复。B 只修改 epc、用户寄存器与受控返回值。首个用户 sp 16字节对齐，argc 在 a0、argv 在 a1；其余约定由 crt0 与 exec 共同遵守。

trap 分工：A 保存硬件现场、区分 cause、分发中断；用户 ecall 交 B 的 syscall_dispatch；ecall epc 增加4后返回；用户非法访问/指令交 B 的 proc_fault；内核错误按 panic 诊断。timer 交 B 的 proc_tick，设备 IRQ 交对应 A 驱动；不得把所有 page fault 都当成可忽略错误。

### 5.3 A 的交接验收

D2 冻结头文件；D3 用户映射/copy/trap 可用；D4 驱动稳定。A 交付测试涵盖空范围、跨页、未映射第二页、只读目标、地址溢出、部分分配失败、重复退出后回收。A 的内核文件不直接修改 B 私有的进程状态。

## 6. B：进程、同步与生命周期契约

### 6.1 PCB 与状态边界

proc 的完整定义归 B；跨模块允许的概念字段为 pid、state、aspace 指针、trapframe 指针、内核栈、context、parent、exit_status、cwd、fds、统计。A 通过访问器取得 aspace/trapframe，不按未公开偏移读 PCB；C 通过文件调用上下文取得 cwd，不保存 proc 指针至磁盘对象。

状态只允许 UNUSED→EMBRYO→RUNNABLE→RUNNING，以及 RUNNING↔SLEEPING、RUNNING→RUNNABLE、RUNNING→ZOMBIE→UNUSED。EMBRYO 不进入调度；创建失败回 UNUSED；ZOMBIE 保留 pid/parent/status 到 wait 成功回收。

```c
struct proc *proc_current(void);         // 启动期允许 NULL
struct aspace *proc_aspace(struct proc *p);
struct trapframe *proc_trapframe(struct proc *p);
pid_t proc_pid(struct proc *p);
int proc_fork(void);                     // 父返回子pid，子a0=0
int proc_wait(uint64_t user_status);     // 0表示不接收status
_Noreturn void proc_exit(int32_t status);
_Noreturn void proc_fault(int32_t reason);
void proc_yield(void);
void proc_tick(bool from_user);
int proc_sleep_ticks(uint64_t ticks);
void proc_sleep(void *chan, struct spinlock *held);
void proc_wakeup(void *chan);
size_t proc_snapshot(struct procinfo_v1 *dst, size_t cap);
```

proc_fork 在分配 PID、内核栈、深复制地址空间、dup文件对象与cwd引用全部成功后才发布 RUNNABLE。任何一步失败清理已取得的全部资源。C 的 file_get/inode_get 是引用递增，不能在引用计数满时悄悄溢出。

exit 先释放本进程 FD/cwd及可在当前栈上安全释放的资源，再在进程锁下发布 ZOMBIE 并唤醒 parent。不能在当前栈仍使用时释放内核栈或当前 trapframe/aspace；由调度切离后、wait回收阶段释放。退出过程不持有 proc 锁调用可能睡眠的 file_put。

wait 选一个僵尸子进程，先验证/写出status，再回收；status指针错误返回 EFAULT，并保留子进程可再次 wait。没有子进程返回 ECHILD；有子进程但未退出则按条件睡眠。父退出后子进程转交 init；init 循环回收孤儿；init 自身退出视为系统终止性错误并诊断。

proc_fault 在用户异常上编码 status=`0x100+reason`，reason取项目定义的小正整数，并记录 cause/epc/tval。V1 无通用信号、kill、线程或可中断 syscall。

### 6.2 锁和睡眠

```c
void spin_init(struct spinlock *lk, const char *name);
void spin_lock(struct spinlock *lk);
void spin_unlock(struct spinlock *lk);
bool spin_holding(struct spinlock *lk);
void mutex_init(struct mutex *m, const char *name);
void mutex_lock(struct mutex *m);         // 可睡眠
void mutex_unlock(struct mutex *m);
```

spin_lock 使用嵌套关中断计数；最后一次 unlock 恢复进入前中断状态。自旋锁下不得做磁盘 I/O、文件解析或普通调度。唯一特许是 proc_sleep(chan,held)：调用者持有条件锁，B 在同一受保护窗口登记 SLEEPING并释放held，调度醒来后重新取得held才返回。调用者必须使用 while循环重查条件；wakeup 不表示条件必然成立。

锁条件与 channel 生命周期由调用者保证；对象释放前必须没有睡眠等待者。中断处理只使用相应短自旋锁更新条件、再唤醒，不取得 mutex 或 fs_lock。proc_sleep 与 wakeup 的内部进程锁顺序由 B 实现并测试，跨模块调用者不得另行持有 proc 内部锁。

V1 内核不在任意 C 指令处抢占：中断可以进入并返回，普通 syscall 在安全点阻塞或返回用户前调度；不存在“内核完全关中断运行所有操作”的约定。

ticks 是开机以来 timer 中断计数，统计有界快照；cpu_ticks仅在中断来自用户运行时累加，context_switches 在切入该进程时累加，不能将其宣传为精确执行时间。sleep(0)立即返回0；ticks加法溢出拒绝；sleep不持有文件/事务锁。

## 7. 系统调用与用户 ABI

### 7.1 ABI 和编号

U模式 ecall；a7=syscall号，a0— a5=最多6参数；a0=有符号64位返回值。V1 不兼容 Linux 编号；未知号返回-ENOSYS。所有用户指针先当 uint64_t 值接收，再 copy，禁止强转后直接解引用。

| 号 | 用户函数 | 成功返回 | 参数与约束 | 内核主责 |
|---:|---|---|---|---|
| 1 | int fork(void) | 父子pid/子0 | 无参数 | B/A |
| 2 | void exit(int status) | 不返回 | int32状态 | B |
| 3 | int wait(int *status) | 子pid | NULL允许 | B |
| 4 | int exec(const char *path,char *const argv[]) | 不返回旧程序 | argv必须NUL结尾，数量/总长受限 | B/C/A |
| 5 | int getpid(void) | 当前pid | 无参数 | B |
| 6 | int sleep(uint64_t ticks) | 0 | 以tick计 | B |
| 7 | int64_t sbrk(int64_t delta) | 旧brk地址 | 错误为负值，用户地址低于2^63 | B/A |
| 8 | uint64_t uptime(void) | tick数 | 使用64位；实验期不允许溢出 | B |
| 9 | int open(const char *path,int flags) | 最小空闲fd | 标志见下文 | B/C |
| 10 | ssize_t read(int fd,void *buf,size_t n) | 实际字节，EOF=0 | n=0无缓冲访问 | B/C |
| 11 | ssize_t write(int fd,const void *buf,size_t n) | 已提交/发送字节 | 允许部分成功 | B/C |
| 12 | int close(int fd) | 0 | 无效fd返回EBADF | B/C |
| 13 | int dup(int fd) | 最小空闲新fd | 共享同一打开文件对象 | B/C |
| 14 | int pipe(int fds[2]) | 0 | [0]读端，[1]写端；整体成功或回滚 | B/C |
| 15 | int mkdir(const char *path) | 0 | 已存在返回EEXIST | C |
| 16 | int unlink(const char *path) | 0 | V1仅普通文件，打开者存在则EBUSY | C |
| 17 | int chdir(const char *path) | 0 | 必须目录；cwd引用替换 | B/C |
| 18 | int fstat(int fd,struct stat_v1 *out) | 0 | 固定ABI输出 | C/B |
| 19 | ssize_t getdents(int fd,struct dirent_v1 *out,size_t cap) | 返回条目数 | cap以条目计；推进目录偏移 | C/B |
| 20 | int meminfo(struct meminfo_v1 *out) | 0 | 结构版本见下 | A/B |
| 21 | ssize_t ps(struct procinfo_v1 *out,size_t cap) | 条目数 | cap以条目计，允许截断 | B |
| 22 | int fsstat(struct fsstat_v1 *out) | 0 | 文件系统/事务统计 | C/B |

没有 lseek、rename、硬链接、软链接、权限/用户管理、rmdir、fsync 等 V1 syscall。mkdir保留目录层次；unlink不删除目录，返回EISDIR。Shell通过chdir提供cd；不把mkdir+rmdir支持混淆。

open标志固定：O_RDONLY=0、O_WRONLY=1、O_RDWR=2、O_CREATE=0x100、O_TRUNC=0x200；其他位或访问模式3返回EINVAL。O_TRUNC需要写权限；目录只读打开；不存在且无CREATE返回ENOENT；CREATE遇到已存在普通文件按原文件打开，TRUNC时原子清空；遇到目录则按目录规则，禁止写。V1不支持APPEND、EXCL。

### 7.2 用户输出结构

全部小端、自然8字节对齐、固定宽度；预留字段输出为0，不泄漏内核填充。C头文件用static_assert验证大小与偏移。数量过大先检查cap*sizeof溢出再检查用户范围。

```c
struct stat_v1 {              // 32字节
    uint32_t version, type;  // version=1；NONE=0 REG=1 DIR=2 CONSOLE=3 PIPE=4
    uint32_t ino, nlink;
    uint64_t size, reserved;
};
struct dirent_v1 {            // 40字节；与磁盘目录项不是同一结构
    uint32_t ino, type;
    char name[28];            // NUL结尾
    uint32_t reserved;
};
struct meminfo_v1 {           // 40字节
    uint32_t version, size;
    uint64_t total_pages, free_pages, allocated_pages, alloc_failures;
};
struct procinfo_v1 {          // 56字节
    uint32_t version;
    int32_t pid, ppid;
    uint32_t state;
    uint64_t user_ticks, context_switches, user_bytes;
    char name[16];            // 包含NUL
};
struct fsstat_v1 {            // 80字节
    uint32_t version, size;
    uint64_t total_data_blocks, free_data_blocks;
    uint64_t total_inodes, free_inodes;
    uint64_t committed_txns, aborted_txns, replayed_blocks;
    uint64_t raw_block_writes, logical_bytes_written;
};
```

内核填version=1、size=sizeof输出结构；V1调用方使用配套头文件，不通过用户传size协商版本。ps/getdents cap=0返回0，不复制；有截断时调用方自行用容量/目录偏移继续；ps是瞬时快照、不提供稳定遍历游标。getdents按目录槽索引推进偏移，跳过空项，禁止按用户结构字节大小解释磁盘偏移。

### 7.3 用户复制与副作用次序

read/write先验证fd、数量和整个用户范围，使用最多2048字节内核bounce buffer分块，不在小内核栈上放大数组。write在进入单个文件事务前copyin本次块，避免持锁跨用户复制异常；read通过file_read读到bounce时推进共享offset，随后copyout。V1单线程且映射稳定，已预校验的copyout必须成功；因此普通EFAULT在读取和推进offset之前返回。若预校验成功后copyout仍异常，属于内核缺陷，记录并停止当前进程，不声称已有偏移副作用被回滚。未来支持多线程或可失效映射时，需要重新设计pin或偏移提交协议。

如果后续分块发生资源/设备错误，返回已完成正字节数；尚未完成任何字节才返回负错误。read/write n=0仍验证fd，但不解引用buf。open复制路径后再产生创建副作用。pipe先验证输出区，再预留两个fd和对象，copyout成功后才发布，失败全部回滚。

fork/exec/pipe/open失败不可遗留半个可见对象。exec先复制path和argv，再建立新地址空间，验证ELF并布置栈，最后原子替换；旧地址空间仅在切换到内核安全状态后销毁。exec成功保留cwd和全部fd，V1没有CLOEXEC。

### 7.4 ELF 检查

仅接受ELF64小端RISC-V ET_EXEC；校验程序头表范围、偏移溢出、filesz≤memsz、文件边界、用户VA范围、段不重叠、p_align合法且偏移/地址满足对齐要求、入口位于可执行段。拒绝W+X段及与栈/guard等保留区域冲突。PT_LOAD中BSS部分清零，不能靠磁盘填充碰巧为0。坏ELF返回ENOEXEC，旧程序仍可运行，所有中间资源回收。

## 8. 文件对象、FD、控制台与管道

### 8.1 所有权与内核接口

B拥有每进程FD表和fd分配/摘除；C拥有全局file对象表、引用计数和普通文件后端；B拥有pipe对象和pipe操作实现。控制台字符输入输出由A提供，C通过file后端适配。file对象可以是INODE、CONSOLE或PIPE；同一对象只属于一种类型。

```c
struct file; struct inode; struct pipe;
int file_new_inode(struct inode *ip, uint32_t mode, struct file **out);
int file_new_console(uint32_t mode, struct file **out);
int file_new_pipe(struct pipe *p, bool write_end, struct file **out);
void file_get(struct file *f);             // 有效活跃引用，溢出为内部不变量失败
void file_put(struct file *f);             // 最后引用关闭后端；可睡眠
ssize_t file_read(struct file *f, void *kbuf, size_t n);
ssize_t file_write(struct file *f, const void *kbuf, size_t n);
int file_stat(struct file *f, struct stat_v1 *out);
ssize_t file_getdents(struct file *f, struct dirent_v1 *out, size_t cap);
struct file *fd_get(struct proc *p, int fd); // B：返回额外引用，调用方file_put
int fd_install(struct proc *p, struct file *f); // 成功消费传入的一份引用
int fd_remove(struct proc *p, int fd, struct file **out); // 返回表原持有引用
int pipe_create(struct file **read_end, struct file **write_end); // B调用C分配包装
ssize_t pipe_read(struct pipe *p, void *buf, size_t n);
ssize_t pipe_write(struct pipe *p, const void *buf, size_t n);
void pipe_end_close(struct pipe *p, bool write_end);
```

file_new_inode成功取得自己的一份inode引用，不消费调用者原引用；调用者仍须inode_put原引用。其他new函数同样在成功后取得后端引用，失败不改变调用方原所有权。pipe_create内部负责pipe初始所有权：只有两端file均建立后才对外发布；失败释放全部，不能要求调用者猜测半成功状态。

fd_install成功后调用者不再put该份引用；失败则原引用仍归调用者。fd_get在有效FD上先增引用再释放表锁；不要拿出裸指针后才增加引用。close先摘除fd，再在锁外file_put。dup安装同一个file的额外引用；fork复制FD表但指向相同file。因此**父子和dup共享打开文件偏移**，两次独立open则不共享偏移。

inode file用每对象io_mutex保护共享offset；读写锁顺序为file.io_mutex→fs_lock。pipe后端不使用通用file.io_mutex串行读写，否则可能让持锁的阻塞读妨碍其他操作；由pipe自己的条件锁保护。CONSOLE也使用自己的输入条件锁，输出可按短段串行。

### 8.2 管道细节

容量PIPE_CAP=512字节，环形缓冲；readers/writers计数是活跃端点file对象数，不是fd引用数。同一端file经dup/fork共享，只有其最后file_put才调用一次pipe_end_close。两个方向分别有一个端点file；pipe对象在两端都关闭且没有进行中的I/O引用后释放。

- read：有数据先返回最多n字节；空且writers>0则睡眠；空且writers=0返回EOF=0。
- write：readers=0，未写任何字节时返回-EPIPE；已写部分则返回已写字节。满且readers>0则睡眠。
- 关闭任一端唤醒相应等待者；不能在自旋锁内释放页或执行file_put。
- n=0返回0但保留fd校验。V1不保证多写者消息原子性；字节顺序按实际加锁写入次序。

Shell只要求单管道。子进程关闭不用的两端、dup到0/1并关闭多余fd；父进程关闭两端后wait两个子进程。重定向先close目标fd，再open/dup取得最小空闲fd；所有错误路径回收已创建子进程/端点，不留住写端导致EOF永不到达。V1内置cd由Shell父进程执行。

## 9. A：块设备和屏障接口

```c
struct block_caps {
    uint32_t sector_bytes;       // 必须512
    uint32_t atomic_model_bytes; // 模型固定512，不是硬件保证
    uint64_t sector_count;       // 必须至少32768；V1仅使用前32768
    bool flush_supported;        // 真实virtio flush协商且实现后才能为true
};
int block_init(void);
void block_get_caps(struct block_caps *out);
int block_read(blkno_t bno, void *dst512);
int block_write(blkno_t bno, const void *src512);
int block_flush(void);           // 不支持返回-ENOTSUP
int storage_fence(void);         // 根据明确运行profile执行，见下
```

block_read/write处理一个完整512字节块；范围外EINVAL；同步返回，缓冲由调用者持有至返回。write返回0只表示请求完成，不能自动解释为真实稳定介质持久化。A序列化所有请求，一个请求在途；不得借用调用者缓冲至函数返回之后。读失败时dst内容不可用；写失败可能已改变介质，禁止重试后假定操作未发生。

运行profile固定两种，启动打印并写入实验manifest：

| profile | storage_fence语义 | 可以声称什么 |
|---|---|---|
| model-ordered-512（默认） | 等待此前同步写完成，记录MODEL_FENCE；0不代表真实flush | 仅在有序512字节原子写前缀模型内验证协议 |
| virtio-flush（条件扩展） | 必须实际调用block_flush且成功，失败不降级 | 说明已验证配置、缓存与flush边界，仍不泛称任意硬件掉电安全 |

默认profile下block_flush仍返回ENOTSUP；不能以storage_fence成功掩盖它。profile不可运行中静默切换。挂载和报告记录“逻辑持久化模型”，用户write成功在默认profile下仅对声明模型作持久性解释。

设备异常运行期可返回EIO/ETIMEDOUT；若设备还可能DMA写入，A必须完成设备隔离/重置才能释放请求页。无法确认隔离时停止块设备或panic，不能释放在途DMA页让其污染其他对象。启动轮询路径允许宿主watchdog识别无响应，但内核不得把超时伪装成成功。

## 10. C：磁盘格式 V1

### 10.1 布局

所有整数小端、明确序列化；公共disk结构使用固定大小及static_assert，主机工具按偏移独立解码，禁止直接依赖宿主结构体填充。

| 块号 | 数量 | 内容 | 说明 |
|---|---:|---|---|
| 0 | 1 | 保留 | 全零，不执行引导 |
| 1 | 1 | superblock | 正常运行只读 |
| 2 | 1 | 日志commit块 | 全零表示无已提交活动事务 |
| 3 | 1 | 日志descriptor块 | 16个目标及数据CRC |
| 4—19 | 16 | 日志payload | 第i项对应4+i |
| 20—51 | 32 | inode表 | 256个，每个64字节 |
| 52—59 | 8 | 块分配bitmap | 每块4096位，共32768位 |
| 60—32767 | 32708 | 普通数据/目录/间接索引块 | 日志target只允许20及以后 |

bitmap位号等于磁盘块号，LSB-first；0—59必须标为已分配；数据区已分配但不可达视为泄漏。没有独立inode bitmap，type=0即空闲。inode0保留，root inode=1；mkfs初始化root、/bin、用户ELF等，输出镜像SHA256及已占用资源清单。

superblock：前64字节为16个uint32_t，顺序是magic=0x4c495448、format_version=1、block_bytes=512、total_blocks=32768、inode_count=256、inode_start=20、inode_blocks=32、bitmap_start=52、bitmap_blocks=8、data_start=60、log_commit=2、log_desc=3、log_payload=4、log_capacity=16、root_ino=1、features=0。偏移64—507为零，508—511为CRC32（计算时此字段视为0）。

CRC32统一使用反射CRC-32/IEEE：poly=0xedb88320、init=0xffffffff、xorout=0xffffffff；对完整512字节计算，CRC字段按0处理；测试向量ASCII `123456789`→0xcbf43926。CRC只用于检测，不是任意损坏的完整正确性证明。

### 10.2 inode 与目录

```c
struct dinode_v1 {            // 恰好64字节，磁盘字段需小端编码
    uint16_t type;            // 0 FREE，1 REG，2 DIR
    uint16_t nlink;           // V1存活对象固定1，不按.和..递增
    uint32_t size;
    uint32_t direct[8];
    uint32_t indirect;        // 0或一个含128个uint32_t块号的索引块
    uint32_t generation;      // 回收重分配递增，溢出拒绝重用
    uint32_t reserved[4];
};
struct disk_dirent_v1 {       // 32字节，16条/块
    uint32_t ino;             // 0表示空槽；其余字段空槽时清零
    char name[28];            // 最多27字节+NUL
};
```

普通文件最大(8+128)*512=69632字节，无稀疏文件；分配内容初始为0。末尾不完整块的有效内容只到size；大小之外的字节不对用户暴露。目录最多64槽（含.、..），最多4个直接块，不用间接索引；目录size按32字节整槽计，删除留下空槽不必缩短size。

目录必须包含.指向自身、..指向父；root的..指向root。除.和..外，不允许硬链接、目录多父或环。nlink的V1值1表示单个命名所有权，fsck不按所有dirent包括点项去算POSIX链接数。此规则必须在文档说明，避免检查器按另一套规则误报。

路径规则：绝对路径从root，相对路径从cwd；连续/合并；.和..按目录解析；末尾/要求目标为目录；空路径EINVAL；超长返回ENAMETOOLONG，禁止截断。名称不允许/或NUL嵌入；创建/删除最后分量为.或..返回EINVAL。无符号链接、挂载点或权限模型。

FS_DISK_VERSION=1、TRACE_VERSION=1、UAPI_VERSION=1、RESULT_SCHEMA_VERSION=1彼此独立。C变更磁盘格式必须出新版本和新mkfs样本，A更新解析器，B拒绝旧样本混测；禁止在恢复测试前自动mkfs迁移。

## 11. C：缓存、文件系统与打开引用

```c
struct buffer; struct inode; struct txn;
int bread(blkno_t bno, struct buffer **out); // 成功持有buf mutex及1引用
void brelse(struct buffer *b);              // 释放buf mutex和调用引用
void bpin(struct buffer *b);                // 活跃buf额外pin，禁止驱逐
void bunpin(struct buffer *b);
uint8_t *bdata(struct buffer *b);            // 仅持有buf mutex时访问
blkno_t bnumber(const struct buffer *b);
int fs_mount(void);                         // 完成校验和恢复后才成功
int fs_open(struct inode *cwd, const char *path, uint32_t flags,
            struct file **out);             // 成功返回1份file引用
int fs_mkdir(struct inode *cwd, const char *path);
int fs_unlink(struct inode *cwd, const char *path);
int fs_lookup_dir(struct inode *cwd, const char *path, struct inode **out);
void inode_get(struct inode *ip);
void inode_put(struct inode *ip);
int fs_exec_open(struct inode *cwd,const char *path,struct inode **out);
ssize_t fs_pread(struct inode *ip,void *dst,size_t n,uint64_t off);
void fs_exec_close(struct inode *ip);
void fs_stats(struct fsstat_v1 *out);
```

目录/inode/位图等元数据由单个可睡眠fs_lock串行保护，V1不再叠加每inode读写锁。对外FS函数内部取得fs_lock；调用者禁止持有fs_lock再调用它们；C内部使用显式`_locked`私有函数，避免递归锁。普通read读取目录返回EISDIR，目录内容只经getdents输出；PIPE的getdents返回ENOTDIR，CONSOLE同样返回ENOTDIR。

缓存每块只允许一个buffer实例；查找/引用受短cache_lock保护，块内容受buf mutex保护。未修改的读缓存可驱逐；事务修改块pin到提交/回滚完成。V1没有后台写回线程，未提交dirty不得由brelse或驱逐偷偷写回。

fs_pread不改变打开文件offset，供ELF按偏移读取；fs_exec_open取得稳定的busy引用，fs_exec_close释放。普通file对象也持有busy引用；unlink普通文件遇到busy_refs>0返回EBUSY。lookup的临时内部引用不计busy_refs；C必须区分内部缓存引用与外部使用引用，不能简单用inode.ref>1判忙。

exec加载期间持有busy引用，读出后用户执行不再依赖该文件，可关闭引用；这时允许unlink。cwd持有普通inode引用且必须目录，chdir先取得新引用再替换旧引用。目录V1不能删除，避免cwd删除与孤儿目录回收复杂度。

打开O_TRUNC也采用同等修改协议；可以清空仍被打开的文件，其他打开对象offset保留，后续read若offset≥size返回0。V1 write在offset>size时拒绝EINVAL，防止制造稀疏文件。不得把truncate后旧offset写入悄悄当作append。

## 12. C：事务与恢复契约

### 12.1 API 与排他边界

```c
// 以下仅供C的FS实现调用，B不得绕过文件层直接操作txn。
int txn_begin(uint32_t reserve, struct txn **out); // 调用者已持有fs_lock
int txn_touch(struct txn *tx, struct buffer *b);  // 调用前持有buf mutex
int txn_commit(struct txn *tx);
void txn_abort(struct txn *tx);                  // 仅提交标志持久化前合法
int fs_recover(void);                           // 挂载内部、用户请求前
```

reserve为本次最多修改的不同home块数，1—16；单活动事务，不支持嵌套。begin在任何修改前预留日志额度、undo槽和必要内存，失败没有副作用。txn_touch必须在第一次写buffer之前调用：保存512字节前镜像、登记target并pin；同块重复touch不增加槽数。超过reserve返回ELOGFULL，FS必须abort整个尚未提交事务。

为了保证失败回滚，V1明确选择**前镜像undo方案**：最多16份缓存块前镜像，加内存inode状态/分配计数快照；在begin时预留，不在持有自旋锁时分配。abort恢复所有buffer和内存状态、统计与分配结果，解除pin。新建inode或block也必须经事务修改对应inode表/bitmap并可回滚。内存inode更新可在提交成功后统一从最终缓存解码，以减少独立快照，但不得让外部观察半成品。

txn_abort不向磁盘写回未提交内容；旧日志payload可残留，commit块为空时忽略。用户file.offset只在对应分块事务成功后推进；write错误不能让offset提前前进。

### 12.2 日志编码

descriptor块偏移：0 magic(u32)=0x4c444553；4 version(u32)=1；8 txn_id(u64)；16 count(u32)；20 descriptor_crc(u32)；24 reserved(u64)=0；32开始16项，每项target(u32)、payload_crc(u32)；160—511为0。未使用项清零，count为1—16，target去重且在[20,32768)。

commit块偏移：0 magic(u32)=0x4c434f4d；4 version(u32)=1；8 txn_id(u64)；16 count(u32)；20 descriptor_crc(u32)；24 commit_crc(u32)；28 flags(u32)=0；32—511为0。计算各自CRC时仅将各自CRC字段置0。payload_crc覆盖对应完整512字节。txn_id在一次挂载内单调增加，禁止溢出；重启可从1重新开始，因为新的日志内容只能在持久清空旧commit后写入。

commit为空仅指整块512字节全零；非零但CRC/格式错误不得当作“没提交”无声忽略，而应ECORRUPT并拒绝普通挂载。有效commit必须与descriptor和payload全部校验相符后才允许重放；descriptor不能指向super/log/保留块。禁止信任未校验count用于越界循环。

### 12.3 提交与错误语义

```mermaid
stateDiagram-v2
    [*] --> ACTIVE: begin与预留
    ACTIVE --> ABORTED: 提交前可控失败
    ACTIVE --> LOGGED: 写payload与descriptor并fence
    LOGGED --> COMMITTED: 写commit并fence
    COMMITTED --> INSTALLED: 安装home块并fence
    INSTALLED --> CLEAN: 清零commit并fence
    CLEAN --> [*]: 解除pin并返回成功
    ABORTED --> [*]: 恢复内存并释放预留
    COMMITTED --> RECOVERY_REQUIRED: 后续I/O失败
    INSTALLED --> RECOVERY_REQUIRED: 清理结果不确定
```

写payload/descriptor失败且尚未尝试commit写时：可恢复内存并返回EIO；若设备状态不可靠仍应停止服务。**一旦尝试提交标志写入，若该写入或fence失败，其持久化结果不确定，禁止按普通abort继续运行。**进入RECOVERY_REQUIRED，保留磁盘与诊断，停止文件服务或整机；下次启动检查日志。这一分支也适用于提交后home安装或清理失败。

txn_commit返回0仅在home安装、commit清空和最终fence都成功后；这样下一事务可以安全复用日志。发生不确定结果时应用不能得到“确定未提交”承诺，报告标为IO_UNCERTAIN，不纳入正常旧/新二选一断言。默认故障切点实验不注入EIO，EIO属于单独错误测试矩阵。

大write按**最多2048字节且最多跨4个数据块**的片段处理：先按offset到块边界计算实际片长，避免未对齐2048字节触及5块。每片事务计入数据、bitmap、inode、可能的间接索引全部home块；按最坏路径确认≤16。逻辑操作开始前检查offset+n溢出与MAXFILE；若整体越界直接EFBIG而不写入。额度不足的操作修改前拒绝，不赌运行时恰好足够。

truncate/unlink可能释放多块，但触及的是bitmap、inode表和目录等修改块；被释放数据块本身不用清零。C必须列最坏不同home块数证明其≤16。bitmap最多8块，另加inode表、目录数据/父inode、索引更新等；若实现新增额外写块必须重算。敏感数据擦除不属于V1。

### 12.4 恢复

先验证super、日志边界和commit；空commit忽略残留descriptor；有效commit完整验证后按descriptor顺序写home，再fence，清零commit，再fence。重复安装同样的新内容必须幂等。任何失败均保留可恢复信息，不能清空日志后继续。

恢复入口不调用普通txn_begin，也不把日志自身写入新日志。恢复结束后普通缓存必须反映恢复后的数据：启动期缓存仅含必要读块，安装后使相关缓存失效或更新，禁止沿用旧inode/bitmap。恢复完成事件发出后才允许普通挂载及init启动。

无日志对照采用同布局和同文件算法，按相同home块登记顺序直接安装最终块；不生成有效commit。其错误处理、资源上限和工作负载保持一致。记录实际写序并寻找真实失败切点，不保证每个工作负载都必然产生反例。

## 13. 全局锁顺序、资源归属与禁止事项

允许的常见锁链：**普通file.io_mutex → fs_lock → buffer mutex → 短cache/device spinlock**。fs_lock内部的事务只表示状态，不再取得第二个全局事务mutex。缓存索引锁不得持有着等待buffer mutex；应先增引用、释放索引锁，再取得buffer mutex并重查。

进程表/FD表spinlock只用于取引用、更新短状态；释放后才能file_put、取得file.io_mutex或fs_lock。驱动IRQ只操作device短锁并wakeup，不反向取得buffer/file/fs锁。pipe条件锁与FS路径分离；同一调用不能拿pipe锁再访问文件系统。

| 资源 | 创建方 | 活跃所有者 | 释放时点 |
|---|---|---|---|
| 普通物理页 | A | 当前分配调用方或aspace | 所有映射/引用移除后由A释放 |
| 用户页表与trapframe | A | B的进程持有aspace所有权 | exec替换或僵尸回收安全阶段 |
| 内核栈 | B调用A分配 | B的进程 | 不在该栈运行后，由回收方释放 |
| fd表项 | B | 该进程持有一份file引用 | close/exit或fork失败回滚 |
| file对象 | C | fd/正在执行syscall的额外引用 | 最后一份file_put后关闭后端 |
| inode缓存引用 | C | file、cwd、exec句柄或内部短引用 | 对应持有者put；busy计数另行维护 |
| buffer引用/pin | C | 当前调用者/活动事务 | brelse；pin在提交/abort结束释放 |
| pipe页与端点状态 | B | 两端file和进行中I/O引用 | 两端关闭且无使用者 |
| DMA请求内存 | A | 块设备驱动 | 请求完成或确认设备隔离后 |
| 崩溃镜像 | B | 独立实验目录 | 保留失败样本，禁止恢复前重新格式化 |

返回资源指针的接口必须写清“新引用、借用还是消费”。借用仅在上层持有者生命周期内有效。禁止隐式跨线程/跨进程保存借用指针；禁止仅通过“单核不会并发”跳过中断与睡眠引起的交错。

## 14. 写轨迹与观测事件协议

### 14.1 采集边界

A在所有原始块写请求完成处统一发事件，包括日志payload/descriptor/commit、home安装、清零commit和恢复写。C不能绕过block_write写磁盘。一次在途请求保证成功完成事件顺序就是V1模型采用的写序。

在调用提交给设备前，A保存本次512字节内容的不可变快照；成功完成后才发WRITE_OK；失败发WRITE_ERROR并标记轨迹不适用于纯前缀恢复证明。不能发事件后再读取可能被修改的原始buffer来编码payload。

Trace模式固定通过串口输出以`@@LITHE1 `开头的单行JSON。普通日志不允许以该前缀开头；所有事件行输出串行，禁止与其他串口字符交织。二进制payload采用标准Base64，512字节编码后684字符；事件行允许到1536字节，B的采集器不得按80/256字节行长截断。

调试trace可降低运行速度，性能测量需关闭trace或单列trace开销。A的输出路径不取得fs/file锁，避免递归；可以轮询串口，不能在持有device自旋锁时打印完整payload。

### 14.2 必选事件

所有事件包含schema=1、run_id、boot_id、seq、event；seq从1连续增长、覆盖本次boot全部trace事件。run_id来自host启动参数/只读配置文件，boot_id由host为每次启动分配。实现第一版若不支持启动参数，可通过镜像内只读测试配置提供，但记录其hash且不改变待恢复镜像；更推荐QEMU fw_cfg，由A实现读取。不得让恢复流程为了写run_id去修改被测磁盘。

```json
{
  "schema": 1,
  "run_id": "create-log-001",
  "boot_id": "normal-0",
  "seq": 12,
  "event": "WRITE_OK",
  "write_index": 3,
  "block": 4,
  "length": 512,
  "data_b64": "<512字节内容的Base64，示例占位不可作为测试输入>",
  "data_crc32": "12345678",
  "phase": "LOG_PAYLOAD",
  "txn_id": 1
}
```

| event | 必选额外字段 | 生产者 | 消费意义 |
|---|---|---|---|
| BOOT | git_commit、disk_version、profile、trace_version | A/B | 固定配置，必须先于WRITE |
| WRITE_OK | write_index、block、length、data_b64、data_crc32、phase、txn_id | A，C提供phase上下文 | write_index仅成功写递增，从1开始 |
| WRITE_ERROR | block、errno、phase、txn_id | A | 标记含I/O不确定性，正常前缀模型不得使用 |
| MODEL_FENCE / FLUSH_OK | fence_index、after_write_index | A | 区分模型屏障与真实flush |
| OP_BEGIN | op_id、op、参数摘要 | B用户驱动，经只读测试控制入口标记 | 对应工作负载步骤 |
| OP_END | op_id、return_value、after_write_index | B/C | 记录syscall整体返回及已完成字节 |
| TX_BEGIN | txn_id、reserve、op_id | C | 事务与逻辑操作关联 |
| TX_COMMITTED | txn_id、after_write_index | C | commit fence成功边界 |
| TX_ABORT | txn_id、errno | C | 提交前正常回滚 |
| TX_CLEAN | txn_id、after_write_index | C | 可复用日志 |
| RECOVERY_BEGIN | commit_state | C | empty/valid/invalid |
| RECOVERY_END | replayed_blocks、result、after_write_index | C | 恢复结束，尚未运行普通写工作负载 |
| TRACE_END | success_write_count、event_count、trace_sha256可选 | A/B | 采集完整性校验 |

phase枚举：NONE、LOG_PAYLOAD、LOG_DESC、LOG_COMMIT、HOME_INSTALL、LOG_CLEAR、DIRECT_HOME、RECOVERY_HOME、RECOVERY_CLEAR。boot普通写phase由C显式传入trace上下文，仅作解释，模型按WRITE_OK字节重建，不根据phase猜内容。

OP标记使用CONFIG_TEST专用内核控制接口或编译期测试入口，不占用正式UAPI的1—22号。若实现测试syscall，编号范围从0x7000起，默认关闭并记录配置，不允许用户程序任意设置事务状态。测试日志只观测，不替代真实文件操作。

轨迹校验必须检查JSON解析、Base64长度、CRC、seq连续、write_index连续、run/boot一致、块号范围和TRACE_END计数。缺行、重复、截断、WRITE_ERROR或未结束均记TRACE_INVALID，不得把部分轨迹当完整成功轨迹。

### 14.3 基础统计口径

raw_block_writes统计成功的block_write请求，包含日志和恢复；logical_bytes_written仅统计成功提交的用户文件写字节；committed_txns统计commit标志和fence成功的事务；aborted_txns仅计提交前正常abort；replayed_blocks只计恢复home重放成功块。fsstat为启动以来计数，不存磁盘；实验报告注明恢复前后不同boot计数不可直接相减。

总空闲页/块是快照，不拿运行中临时引用波动直接判泄漏。资源回收测试必须在子进程已wait、所有文件已close、缓存状态达到约定稳定点后比较。

## 15. A：独立检查器契约

### 15.1 命令与返回

```sh
python tools/fsck/main.py --image IMAGE --expect EXPECT_JSON --json OUT_JSON
```

退出码：0=结构和已提供的语义检查通过；1=发现一致性/语义错误；2=参数、格式版本或输入不可读取；3=镜像仍有有效已提交日志，必须先恢复；4=损坏日志无法按V1安全解释。没有--expect时只做结构检查，输出semantic_checked=false，不能在报告里算“全部正确”。

独立指A单独实现解析与不变量，不调用C的内核分配、路径、recovery算法；可以共享**只含字段、常量与格式说明**的schema和测试向量，不共享实现。主机检查器只读，不偷偷修复镜像。

### 15.2 检查列表

| ID | 必须检查 | 不应混淆 |
|---|---|---|
| F01 | super版本、CRC、区域范围、不重叠、总大小 | 不信任损坏字段继续解析越界 |
| F02 | commit空/有效/损坏，descriptor与payload匹配 | 有效未清日志应先恢复，不直接当无日志检查 |
| F03 | 固定保留块bitmap置位 | 保留块不计用户泄漏 |
| F04 | inode type、size、generation及索引边界合法 | free inode不允许保有非零size/指针；generation可保留 |
| F05 | 非零数据/索引块均在数据区且已分配 | 间接索引块本身也属于该inode |
| F06 | 普通数据/索引块无重复归属，且无槽内重复引用 | V1无共享数据块 |
| F07 | 文件size需要的所有块存在；超出有效范围的多余指针视为泄漏/不一致 | V1无稀疏文件 |
| F08 | 目录槽/名称终止/重复名称/目标inode合法；.与..正确 | .和..不按普通目录边遍历成环 |
| F09 | root可达；除点项外目录无多父/环；每个活跃inode可达 | V1不允许孤儿inode |
| F10 | nlink符合V1单命名所有权规则 | 不按POSIX目录链接数公式误判 |
| F11 | 数据区bitmap已分配集合等于所有活跃inode拥有的块集合 | 泄漏与重复分配分开报告 |
| F12 | 给定操作语义、文件内容hash、长度、存在性 | 结构通过不代表文件内容正确 |

空文件不分配数据块；inode空闲时保留generation，其余字段清零。目录空槽剩余字节全零。未使用直接指针及间接表项全零。最后块有效数据外尾部字节不作为内容正确性判据，但不能暴露给用户。

检查器开发时必须有一组故意损坏的镜像：错super CRC、目录指向空inode、重复占块、位图漏标、泄漏块、错误文件长度、损坏日志。每种应产出对应错误码，证明检查器不是对所有镜像都返回PASS。

### 15.3 JSON输出

```json
{
  "schema": 1,
  "image_sha256": "<sha256>",
  "disk_version": 1,
  "structural_checked": true,
  "structural_ok": true,
  "semantic_checked": true,
  "semantic_ok": true,
  "needs_recovery": false,
  "counts": {"allocated_inodes": 7, "owned_data_blocks": 20},
  "errors": [],
  "warnings": []
}
```

示例数字仅为字段展示，不是本项目已运行结果。错误项至少含code、inode/block/path中的适用定位、message；不能只输出“失败”而没有位置。

## 16. B：崩溃测试、预期状态与产物契约

### 16.1 工作负载与oracle

工作负载定义保存在tests/workloads/*.json，由B与C确认支持语义，A根据其编写内容判据。每个场景从同一基础镜像副本开始，提供操作前状态、逻辑操作序列、最终状态、事务分片边界、禁止混合状态。

普通文件大write分片，因此必须按真实单片提交点推导允许前缀；create+write是两个syscall、可能多个事务，不能用一个“旧文件/完整新文件”二选一去错误判定合法的空文件或已提交短前缀。测试驱动先使用便于明确判定的小操作，再扩展组合操作。

oracle由工作负载语义和外部内容生成，不从内核声称的“恢复成功”生成。C给出事务协议与操作边界；B记录OP/TX事件；A检查器根据切点已越过的commit边界、已完成syscall和具体操作原子粒度判断。OP_END是观察返回的辅助证据，commit marker前缀才是模型下的关键持久状态；边界附近不可简单把“未打印OP_END”解释为必须回滚。

```json
{
  "schema": 1,
  "scenario": "overwrite-one-chunk",
  "base_image_sha256": "<sha256>",
  "operations": [{"op_id": 1, "op": "overwrite", "path": "/a", "offset": 0,
                  "data_file": "payloads/new.bin"}],
  "allowed_states_file": "expectations/overwrite-one-chunk.json"
}
```

allowed_states列出每个候选整体状态的路径存在性、类型、长度和内容SHA256，不能独立允许每个字段任取旧/新而放过混合态。多事务状态按已提交前缀生成；语义判定程序与原始输入一同保存。

### 16.2 前缀镜像算法

1. 校验base hash与完整trace，获取成功写总数N。
2. 对k=0..N独立复制原始base；按write_index重放前k条WRITE_OK，每条覆盖对应512字节块；保存cut镜像和hash。
3. 同一内核以recovery-only模式启动该cut镜像，不运行init或普通写工作负载；完成fs_recover后输出RECOVERY_END和TRACE_END并停驻。
4. host收到完成事件后终止QEMU并等待进程完全退出，再读取最终磁盘；QEMU采用独立raw副本、单写者，并明确写穿透等host缓存配置，主机存储本身不做断电注入。
5. 调用独立fsck与对应oracle。恢复失败、超时、trace缺失分别记录，不得跳过后只汇报成功样本。
6. 保留每个失败的base标识、cut镜像、恢复后镜像、trace、串口、命令行、版本与判定报告。

这种“正常运行完整采集→主机重建前缀”的方法证明的是声明模型，不是现场在真实设备任意掉电。恢复所需的写轨迹同样必须完整采集。

### 16.3 恢复中再次崩溃

对选定cut镜像I启动一次完整恢复，取得恢复写轨迹R（只含恢复过程写）。从**I本身**出发，枚举R每个前缀生成I_j；再对每个I_j启动同一恢复内核直至恢复完成并检查。不能从正常运行base重放R，因为恢复的起始状态已不同。

V1承诺一次恢复期间所有写前缀上的第二次崩溃验证；不宣称对无限次重启或所有故障排列穷举。报告区分原始切点数N+1、参与二次验证的原始切点数、恢复写前缀数与实际执行数。时间不足时缩减明确的工作负载数量，不把抽样写成全枚举。

### 16.4 命令行与退出码

```sh
python tools/crash/capture.py --base BASE --workload WORKLOAD --out RUN_DIR
python tools/crash/rebuild.py --base BASE --trace TRACE --all --out CUT_DIR
python tools/crash/run.py --cuts CUT_DIR --kernel KERNEL --expect EXPECT --out RESULTS
python tools/crash/recovery_again.py --run RESULTS --out SECOND_RESULTS
python tools/crash/report.py --input RESULTS --output REPORT_DIR
```

命令为待实现契约，参数名称固定。路径参数不得默认为原始镜像可写；要求显式--out，已存在目录默认拒绝覆盖，另设--resume时必须核对manifest hash。runner退出码0=请求的全部样本通过；1=至少一个失败/超时/无效轨迹；2=参数、依赖、环境或版本不匹配。report不得只按退出码0的子集计算通过率。

默认单次boot超时30秒、每个case最多120秒，可通过manifest覆盖；自动重试默认0，允许诊断重试但原超时不可消失。host等待QEMU退出后才能打开镜像，不能两个QEMU同时写一个文件。

### 16.5 manifest与结果

每次run保存manifest.json：schema、run_id、git_commit、kernel_sha256、base_image_sha256、disk_version、trace_version、profile、qemu_version、opensbi_version、qemu_args数组、toolchain版本、seed、workload hash、超时、UTC开始时间、host信息、mode(log/no-log)、trace_enabled。

每个case保存result.json，至少含：scenario、cut_index、successful_writes_total、input_image_sha256、recovered_image_sha256、recovery_boot_id、recovery_exit、fsck_exit、structural_ok、semantic_ok、status、duration_ms、artifact_paths。

status限定PASS、STRUCT_FAIL、SEMANTIC_FAIL、RECOVERY_FAIL、TIMEOUT、TRACE_INVALID、ENV_ERROR、IO_UNCERTAIN。汇总表逐类计数，记录总样本和排除理由；IO_UNCERTAIN不进入无I/O错误的前缀正确性分母，但必须单列，不能算PASS。

结果目录由run_id/scenario/cut-N分层组织，原始输入与失败镜像只追加不覆盖。report图表从result生成，不手工改数字。

## 17. 依赖交付表与关键路径

### 17.1 最晚交付

| 依赖ID | 提供→使用 | 冻结/可用 | 必须交付 | 不可用时并行办法 | 最终联调门槛 |
|---|---|---|---|---|---|
| DEP01 | A→全员：平台/构建 | D1/D1 | 启动工程、运行命令、版本记录 | 不应各建不同工具链 | 三人同commit均可启动 |
| DEP02 | A/B→A/B：trap/context | D1/D3 | 结构、汇编偏移、用户返回 | B可先做主机ELF检查器 | 首个U模式程序输出并退出 |
| DEP03 | A→B：aspace/copy | D2/D3 | mm/uaccess头及失败语义 | 用户程序暂用最小嵌入ELF | 跨页、非法指针和fork隔离 |
| DEP04 | B→A/C：锁和唤醒 | D2/D4 | sync接口及条件锁示例 | 启动期轮询；C主机后端 | 时钟/设备/pipe无丢失唤醒 |
| DEP05 | A→C：block | D2/D3最小、D4稳定 | 单块读写、cap、错误、profile | C使用同接口主机文件后端 | 真正virtio镜像读写通过 |
| DEP06 | C→A/B：disk schema | D1/D2 | fs_disk.h、格式说明、样本与hash | A独立按规范解码 | mkfs→内核→fsck一致 |
| DEP07 | B/C→双方：FD/file | D2/D5 | 引用、offset、close、pipe包装 | 先console file与普通文件stub | fork/dup共享offset且无泄漏 |
| DEP08 | C→B：fs_exec读取 | D3/D5 | exec_open/pread/close | 嵌入ELF打通用户态 | Shell执行/bin独立ELF |
| DEP09 | A→B：trace transport | D2/D8 | WRITE真实快照、完整性事件 | B先用手工生成协议样本 | 重建完整前缀hash等于正常最终盘 |
| DEP10 | C→B：TX/OP边界 | D2/D8 | 阶段事件和分片规则 | B先做固定事务样本 | oracle不误判多事务前缀 |
| DEP11 | C→A/B：recover | D7/D9 | 恢复、只恢复启动模式 | 使用合成有效日志镜像 | 日志重放及清理正确 |
| DEP12 | A→B：fsck | D2格式、D7初版/D10完整 | CLI、结构报告、坏镜像测试 | B跑runner只验证启动，不记正确性通过 | 结构+语义联合判定 |
| DEP13 | B→全员：实验runner | D2 schema/D10 | capture/rebuild/run及超时 | 单切点手工执行留证 | 全部请求样本计入报告 |
| DEP14 | 全员→交付 | D12冻结/D15交付 | 文档、来源、tag、结果、演示 | 不再加入新功能 | 非作者按README复现 |

### 17.2 关键路径与支援条件

关键路径一：启动→页表/trap→用户态→进程→文件读取→磁盘ELF/Shell。D3若用户态未通，A/B优先共同定位，C继续主机格式和文件系统，不全员停工。

关键路径二：磁盘格式→block→缓存/文件系统→事务→恢复→轨迹/检查→批量实验。C不能等D7才通知A/B日志布局；D2提供样本使检查器和工具提前并行。

关键路径三：FD语义→fork引用复制→pipe/dup→Shell组合命令。B/C必须在D2冻结，不能两边各写一个file对象。

若D5后C明显超预算，A帮助缓存/bitmap边界排查，B协助mkfs装入用户ELF与命令测试；C仍负责磁盘格式和协议整体。若B超预算，A/C分别实现简单meminfo/fsstat用户命令，B保留进程/IPC和runner核心。支援不改变接口唯一所有者。

每日状态表为：接口ID、负责人、声明版本、当前状态（DRAFT/DEFINED/STUB/IMPLEMENTED/VERIFIED）、提供方commit、消费者测试commit、失败/阻塞。只有VERIFIED算交接完成；STUB不能记作“接口已完成”。

## 18. 跨模块联调验收用例

| 用例ID | 场景 | 预期 | 参与方 |
|---|---|---|---|
| INT01 | 同commit干净构建、启动、输出版本 | 工具版本与manifest一致 | A/B/C |
| INT02 | syscall缓冲跨有效页与无效页 | EFAULT；无文件/offset副作用 | A/B/C |
| INT03 | fork后父子写同VA | 内容隔离；wait后页回收 | A/B |
| INT04 | 两CPU任务与sleep任务 | 各有进展；sleep不忙等；统计口径明确 | A/B |
| INT05 | open→dup→交替read；fork后继续read | 同file共享offset；独立open不共享 | B/C |
| INT06 | 重复fork/exit/wait及open/close | 页、FD、file、inode无累计泄漏 | 全员 |
| INT07 | 坏ELF、超长argv、无效argv指针 | exec失败原程序保持，临时资源释放 | A/B/C |
| INT08 | 创建跨块文件→关机→同盘重启读取 | 长度/内容正确；禁止自动mkfs | A/C/B工具 |
| INT09 | echo重定向，cat输入重定向，cat管道wc | 正确输出、EOF、子进程回收 | B/C |
| INT10 | 管道空读/满写、关闭读端/写端 | 阻塞唤醒、EOF/EPIPE，无死锁 | B |
| INT11 | unlink正被open/exec读取的文件 | EBUSY；close后可删；inode/块回收 | B/C |
| INT12 | inode满、数据满、FD满、事务额度不足 | 对应错误；未提交状态不流入后续事务 | C/B |
| INT13 | 提交前主动失败后再执行正常写 | 内存undo正确，fsck与内容通过 | C/A/B |
| INT14 | 单事务各写前缀恢复 | 符合其commit边界的整体允许状态 | 全员 |
| INT15 | 日志复用中各写前缀 | 不将旧commit与新payload组合 | C/A/B |
| INT16 | 恢复写各前缀再恢复 | 幂等；最终结构和内容正确 | C/A/B |
| INT17 | trace丢行/重复/CRC错/尾部缺失 | TRACE_INVALID，不能PASS | A/B |
| INT18 | 故意损坏位图、目录、块重复 | fsck准确报错，不修改镜像 | A/C提供样本 |
| INT19 | trace完整N前缀与正常完成盘对比 | 块内容hash一致（无额外未采集写） | A/B/C |
| INT20 | commit写失败/屏障失败 | IO_UNCERTAIN或停止服务，不清日志继续写 | A/C |

INT19的正常完成盘必须在TRACE_END后无额外普通写；若测试退出流程还会写盘，需要把这些写纳入trace再比较。用例是验收目标，任何尚未实现/未执行用例必须标记，不填写虚假PASS。

## 19. 构建、运行、测试与提交接口

| 命令 | 行为 | 镜像规则 |
|---|---|---|
| make all | 构建kernel、用户ELF和主机工具 | 不覆盖已有实验镜像 |
| make image | 显式mkfs产生新的build/base.img | 若目标存在要求显式覆盖参数；绝不由run隐式调用 |
| make run IMAGE=path | 启动所给镜像 | IMAGE必填或明确只使用独立开发盘 |
| make test | 基础回归，每case新副本 | 不写base |
| make crash-test | 轨迹、前缀、恢复、fsck、语义检查 | 独立run目录 |
| make recovery-test | 恢复再崩溃验证 | 以对应cut盘为起点 |
| make report RUN=path | 读取结果生成表格/静态图 | 不改原始result |
| make clean | 清编译中间产物 | 不删results、失败盘、文档和历史记录 |

启动模式必须显式记录：normal、workload、recovery-only；默认normal。recovery-only完成恢复后不得启动会写盘的init，也不得把halt前未刷出的trace算完整。host控制参数读取由A实现、B提供配置及启动命令，D2冻结transport。

发布包至少包括源码/构建环境说明/设计文档/过程记录/三组实验/真实结果索引/来源和增量贡献。大镜像可提供可复现生成入口，但代表失败样本及其hash必须实际可获取。比赛指定平台的公开方式和提交链接按官方当前要求执行。

## 20. 契约变更、待实测项与冻结清单

### 20.1 变更规则

变更记录包含：日期、契约版本、接口ID、原因、旧/新行为、提供方、消费者、迁移方式、受影响用例、对应commit。D1—D2允许集中确定默认值；D7冻结disk/UAPI与资源语义；D12冻结功能。修复实现使其符合契约不需要提高ABI版本，但若改变字段布局、编号、错误语义或持久化承诺，必须显式版本化。

COW是独立扩展，只有达到原分工中的启动条件才开发。引入时另出补充契约，定义共享页引用、PTE_COW、只读段区别、write fault、copyout触发复制、失败清理、TLB失效和as_clone/as_destroy变化；未完成补充契约前不修改V1深复制行为。

### 20.2 实现前必须核实，但已有默认决定的项目

| 项目 | 本文默认 | 提供证据的人 | 不满足时的动作 |
|---|---|---|---|
| 固件/设备环境 | OpenSBI/S模式、128MiB、RV64单核 | A：启动记录与QEMU参数 | 更新平台基线，不让B/C猜环境 |
| 真实flush | 默认不承诺，仅模型屏障 | A：cap与实测；C：协议使用 | 无支持则维持model profile |
| 事务最坏额度 | 日志16槽；片段≤4数据块 | C：逐操作不同home块上界清单 | 先减少片长/操作范围，改格式须同步A/B |
| 64个缓存块是否足够 | 16pin+工作缓冲有余量 | C：最坏路径和低资源测试 | 使用下述ENOMEM/等待规则；不得无限等待自己pin的全部缓存 |
| 工具链/virtio transport | 选定能启动的一组并锁定 | A：版本清单与read/write验收 | D1完成实测选择 |
| trace配置传输 | 优先fw_cfg只读配置 | A/B：启动与recovery-only测试 | 若改为编译期参数，manifest需区分kernel hash，不修改待恢复盘 |
| oracle组合语义 | 外部允许整体状态/提交前缀 | A/B/C：手工推导黄金样例 | 不能自动推导时减少场景并明确限制 |

缓存不足的V1统一返回ENOMEM；等待只有在确实存在可被其他上下文释放的buffer时才允许。活跃事务不得因等待自己的pin而死锁。

### 20.3 D1—D2采用基线时逐项确认

- [ ] A/B/C身份和模块负责人已映射到实际成员。
- [ ] 单核S模式、内存/用户地址布局、工具链和中断路线已验证。
- [ ] mm、trapframe、proc/sync头文件只有唯一版本，汇编偏移有断言。
- [ ] FD共享/引用、busy unlink规则、路径规则和错误码一致。
- [ ] C发布磁盘格式和黄金样本，A能独立解码，B能核对hash。
- [ ] 事务undo、commit不确定性、默认模型profile和恢复阶段已接受。
- [ ] trace字段、传输、完整性检查与启动模式已冻结。
- [ ] 每个DEP接口有负责人、最晚交付和验收用例，没有“大家一起负责”却无人交付。
- [ ] 本文件进入docs/contracts并记录基线commit；所有未实测项有状态。

## 21. 使用本文件的顺序

第1天三人共同确认第1—4、10、13、17节；第2天提供公共头文件、磁盘黄金样本和测试协议样本。随后A按第5/9/15节实现，B按第6—8/14/16节实现，C按第8/10—12节实现，每晚根据第18节增加跨模块回归。

本契约的最终完成标准是三方实现及消费者测试一致，不是文档中的函数数量。每个接口交付都要附头文件、失败行为、资源归属、最小示例和测试结果；每次计划变更同步更新分工、完成清单和评审材料。

## 依据

本文件基于《OS原理赛道_三人15天优化分工.md》细化，并参考用户提供的《2026年操作系统设计赛华东区域赛技术方案-1010.pdf》第1—5页关于内核方向、参考来源、评分、工程/文档/过程材料与平台提交的要求。具体ABI、磁盘格式、数值上限和工具协议均为本项目建议设计，需由实际代码与验收结果证实；不把它们表述为官方硬性要求。
