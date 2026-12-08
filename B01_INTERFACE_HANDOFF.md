# LitheOS B01：公共接口交接与验证记录

日期：2026-12-08（Asia/Shanghai）。范围：v0.1 / B01 Interface Foundation。已纳入用户转交的 A/C 正式确认；本文件随 B01 公共接口提交，实际提交号与推送结果以交付回执为准。未进行团队分支集成或创建 tag。

## 基线与范围

仓库：`D:\vmwareshare\project3331746-`；分支：`dev-B`；开发及正式提交前基线：`9db7fa48a8b5bea3a9c55433f75332d0be027cd4`。

开始时已有 `.gitignore` 修改及 8 个未跟踪 B 文件。此次在已有草稿上增量修改 4 个头文件；全部已有源文件保留。没有已有文档目录，因此只在根目录增加本文件，没有新建文档目录体系。此文件不是成功上传过程记录。

重新读取的四份附件：

- 《OS原理赛道_三人15天优化分工(4).md》：全文303行，正文V2.0。
- 《LitheOS_完整接口契约与依赖关系_V1.0(4).md》：全文862行。
- 《成员x第y阶段第n次上传过程记录_模板(2).md》：全文131行。
- 《过程记录模板使用说明(2).md》：全文73行。

附件没有独立比赛技术要求原文。本文的公共类型、编号与布局是项目约定，不是赛事官方硬性参数。版本合并顺序仍为 v0.1 → v0.2 → v0.3 → v0.4。

## 给 A 的公共定义

唯一 C 定义位于 `include/kernel/proc.h`。A 根据它适配汇编，不维护第二份 C 结构；A/C 通过访问器访问进程，不依赖 PCB 私有偏移。

| 结构 | 字段类型 | 大小 | 对齐 |
|---|---|---:|---:|
| trapframe | 全部 uint64_t，共36个 | 288 | 8 |
| context | 全部 uint64_t，共14个 | 112 | 8 |

全部字段均有 offsetof 断言，字段顺序和类型保持契约原样：

| trapframe 字段（按顺序） | 字节偏移（相同顺序） |
|---|---|
| kernel_satp, kernel_sp, kernel_trap, kernel_hartid | 0, 8, 16, 24 |
| epc | 32 |
| ra, sp, gp, tp | 40, 48, 56, 64 |
| t0, t1, t2, s0, s1 | 72, 80, 88, 96, 104 |
| a0, a1, a2, a3, a4, a5, a6, a7 | 112, 120, 128, 136, 144, 152, 160, 168 |
| s2, s3, s4, s5, s6, s7, s8, s9, s10, s11 | 176, 184, 192, 200, 208, 216, 224, 232, 240, 248 |
| t3, t4, t5, t6 | 256, 264, 272, 280 |

| context 字段（按顺序） | 字节偏移（相同顺序） |
|---|---|
| ra, sp | 0, 8 |
| s0, s1, s2, s3, s4, s5 | 16, 24, 32, 40, 48, 56 |
| s6, s7, s8, s9, s10, s11 | 64, 72, 80, 88, 96, 104 |

`include/kernel/syscall.h` 保留已确认原型：

```c
struct trapframe;
void syscall_dispatch(struct trapframe *tf);
```

a7 为编号，a0～a5 为参数，a0 为有符号64位结果；未知号为 -ENOSYS。A 在识别用户 ecall 后执行一次 `tf->epc += 4`，B 不再次增加。exec 成功后不得覆盖新寄存器，exit 的最终语义是不返回。本次只交付接口，未完成这些系统调用。

全部 proc 契约声明已核对：

```c
struct proc *proc_current(void);
struct aspace *proc_aspace(struct proc *p);
struct trapframe *proc_trapframe(struct proc *p);
pid_t proc_pid(struct proc *p);
int proc_fork(void);
int proc_wait(uint64_t user_status);
_Noreturn void proc_exit(int32_t status);
_Noreturn void proc_fault(int32_t reason);
void proc_yield(void);
void proc_tick(bool from_user);
int proc_sleep_ticks(uint64_t ticks);
void proc_sleep(void *chan, struct spinlock *held);
void proc_wakeup(void *chan);
size_t proc_snapshot(struct procinfo_v1 *dst, size_t cap);
```

`proc_init(void)` 是已有 B 启动接口，保留不变。访问器返回借用指针；`user_status` 是用户地址，0表示不接收状态。

## 给 C 的公共定义与限制

错误码来自 `include/uapi/errno.h`：27个正值，逐项匹配契约；EPERM=1、ENOSYS=38、ECORRUPT=200、ELOGFULL=201。内核失败返回 -E*，不得重新定义编号。

系统调用号来自 `include/uapi/syscall.h`：22项，SYS_FORK=1 至 SYS_FSSTAT=22，全部顺序匹配契约。内核 syscall.h 继续转引编号头以保持现有消费者兼容，不包含第二套编号定义。

B01 保留并明确采用以下唯一公共状态映射。**状态集合来自契约，数值由 B 定义，并非契约原有编号。**

| 状态 | 值 | 含义 |
|---|---:|---|
| UNUSED | 0 | 未使用槽位 |
| EMBRYO | 1 | 创建中，不可调度 |
| RUNNABLE | 2 | 就绪 |
| RUNNING | 3 | 正在运行 |
| SLEEPING | 4 | 等待条件 |
| ZOMBIE | 5 | 已退出，等待回收 |

锁结构沿用已有 B 草稿，不改变字段：

```c
struct spinlock {
    volatile int locked;
    const char *name;
};
struct mutex {
    struct spinlock lk;
    volatile int locked;
    const char *name;
};
void spin_init(struct spinlock *lk, const char *name);
void spin_lock(struct spinlock *lk);
void spin_unlock(struct spinlock *lk);
bool spin_holding(struct spinlock *lk);
void mutex_init(struct mutex *m, const char *name);
void mutex_lock(struct mutex *m);
void mutex_unlock(struct mutex *m);
```

这是可用于编写消费者的声明，不是可链接运行的同步实现。`volatile` 不提供原子互斥。spinlock 的后续实现必须维护嵌套关中断计数，最后一次 unlock 恢复最外层进入前的状态。mutex 是可睡眠锁，不可用自旋锁替代；IRQ 不取得 mutex。

自旋锁下禁止磁盘 I/O、文件解析和普通调度。唯一调度例外是契约定义的 `proc_sleep(chan, held)`：调用者持条件锁，登记 SLEEPING 与释放条件锁必须相对于 wakeup 原子化；醒来重新取得条件锁后返回，调用者用 while 重查条件。channel 必须覆盖等待者的生命周期。上述能力尚未实现，不得在当前内核路径调用并据此声称阻塞正确。

## UAPI 布局与未决 ABI

`abi.h` 保持 pid_t=int32_t、ssize_t=int64_t、blkno_t=uint32_t；增加类型大小和 size_t=8 断言。open 标志保持 O_RDONLY=0、O_WRONLY=1、O_RDWR=2、O_CREATE=0x100、O_TRUNC=0x200。

| 结构 | 大小 | 当前自然对齐 | 字段偏移（按头文件顺序） |
|---|---:|---:|---|
| stat_v1 | 32 | 8 | 0, 4, 8, 12, 16, 24 |
| dirent_v1 | 40 | 4 | 0, 4, 8, 36 |
| meminfo_v1 | 40 | 8 | 0, 4, 8, 16, 24, 32 |
| procinfo_v1 | 56 | 8 | 0, 4, 8, 12, 16, 24, 32, 40 |
| fsstat_v1 | 80 | 8 | 0, 4, 8, 16, 24, 32, 40, 48, 56, 64, 72 |

全部35个 UAPI 字段增加 offsetof 断言；字段类型和顺序逐项对照契约，未使用 packed/aligned。

**dirent_v1 的对齐尚未冻结。** 当前40字节/自然4字节对齐与契约7.2“全部自然8字节对齐”总述存在歧义。保留原定义和已有对齐断言，新增断言只验证当前布局，不解决该歧义。C可按现有定义继续编写配套代码，但不能把这部分 ABI 对齐标为三方最终确认。

## 实际验证与边界

宿主：Windows x64，Python 3.10.11。使用现有 MSVC 14.41.34120 的 x64 C11 前端，仅 /Zs 语法检查，不生成内核、目标文件或可执行文件。RV64编译器未找到；WSL未安装。没有修改 A 的构建系统。

实际验证命令（临时验证脚本保存在仓库之外）：

```powershell
python 'C:\Users\王欣雨\AppData\Local\Temp\litheos_b01_verify_20261208.py'
```

脚本使用的编译器与参数：

```text
C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Tools\MSVC\14.41.34120\bin\Hostx64\x64\cl.exe
/nologo /std:c11 /Zs /W4 /WX
/I D:\vmwareshare\project3331746-\include
/I "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Tools\MSVC\14.41.34120\include"
/I "C:\Program Files (x86)\Windows Kits\10\Include\10.0.22621.0\ucrt"
```

验证脚本从本次重读的契约全文中提取错误码、结构字段和函数声明进行比较，并生成临时 C 验证单元。六个头文件分别独立编译；正序/逆序重复包含；以 C11 _Generic 检查全部结构字段类型及函数指针类型；另有 A/C 最小消费者的语法验证。消费者验证代码不是实际 A/C 实现，未执行链接或运行。

实际原始输出摘录（省略逐项字段/原型 PASS 和编译器回显的文件名）：

```text
PASS 27 exact positive errno values
PASS 22 unique syscall numbers
PASS syscall order matches contract
PASS 14 proc contract prototypes
PASS 7 sync contract prototypes
PASS dispatcher prototype
PASS no invented IRQ API
PASS no packing/alignment attributes
PASS acyclic includes
COMPILE uapi_errno.h.c EXIT=0
COMPILE uapi_syscall.h.c EXIT=0
COMPILE uapi_abi.h.c EXIT=0
COMPILE kernel_proc.h.c EXIT=0
COMPILE kernel_sync.h.c EXIT=0
COMPILE kernel_syscall.h.c EXIT=0
COMPILE all_forward.c EXIT=0
COMPILE all_reverse.c EXIT=0
COMPILE contract_types.c EXIT=0
COMPILE a_consumer.c EXIT=0
COMPILE c_consumer.c EXIT=0
HOST_SYNTAX_PROBES=11 PASS
ASSERTED_LAYOUT trapframe=288 context=112 epc=32 a0=112
ASSERTED_OFFSETS trapframe=36 context=14 UAPI=35
RV64_COMPILE=NOT_RUN
REAL_A_C_LINK_OR_QEMU=NOT_RUN
```

最终验证命令退出码0。先前一次探针因宏头文件形成空翻译单元，MSVC报告 C4206 并在 /WX 下失败；只给验证单元补了 typedef，公共头文件没有为此修改。验证输出解码问题也仅在临时脚本中修正。宿主检查通过不等于 RV64目标编译、真实消费者联调或内核运行通过。

## 本次增量与保护结果

以下统计对比本工作包开始时的实际文件快照，包含原本未跟踪文件；不是仅看 git diff HEAD：

| 文件 | 新增行 | 删除行 | 修改理由 |
|---|---:|---:|---|
| include/kernel/proc.h | 58 | 2 | 补齐50个字段偏移覆盖；说明状态映射来源、借用和地址语义 |
| include/kernel/sync.h | 17 | 14 | 移除未确认IRQ提案，明确同步语义、调用限制及无实现状态 |
| include/kernel/syscall.h | 3 | 0 | 明确B01仅交付接口和未知调用返回约定 |
| include/uapi/abi.h | 51 | 1 | 类型宽度、35个字段偏移断言；标出dirent对齐未决 |
| B01_INTERFACE_HANDOFF.md | 新文件 | — | 本接口交接与验证记录 |

4个已有头文件合计 +129/-17 行。没有改变结构字段、顺序、函数签名、错误码、syscall编号、open标志或状态数值。

字节级对比确认 `.gitignore`、README、mkfs.py、errno.h、UAPI syscall.h、kernel/proc.c、kernel/syscall.c 均未被本次改变；kernel/sync.c仍不存在。完整头文件增量 diff 已在本次验证输出展示。由于这些头文件原本未跟踪，普通 git diff 不会显示它们，不能将其无输出解释为无改动。

## 未完成事项与下一工作包前置条件

| 项目 | 当前状态与责任 |
|---|---|
| A的IRQ接口 | 原型和语义已确认，实际实现与提交尚未交付；B不创建替代API或修改CSR |
| panic/诊断接口 | 原型已确认，A的panic.h/panic.c及实现commit尚未交付 |
| 真实spinlock与mutex | 均未实现；本次不新增sync.c，调用锁函数会缺实现 |
| sleep/wakeup与调度 | 现有占位，无可验收阻塞语义 |
| 生命周期与syscall | 未完成；现有 SYS_EXIT 返回 -ENOSYS 的问题保留待后续工作包，不能当作真实exit |
| proc占位 | yield/tick/wakeup空返回、snapshot固定0、exit/fault/sleep裸trap均保留；不能依赖为已完成机制 |
| dirent_v1 | 对齐歧义待A/B/C确认，不宣称整体用户ABI完全冻结 |
| A汇编、实际消费者与构建 | A接受C布局，trap汇编尚未实现；A的main构建交付未合入dev-B，见确认记录 |
| C消费 | C内核态代码尚未开始；v0.1仅等待真实spinlock，不调用mutex或sleep/wakeup |
| 下一工作包 | B02仅规划真实spinlock；须先取得A的IRQ/panic文件与实现commit，并由用户批准启动 |

不把B01声明交付写成同步可运行、进程完成或团队v0.1验收完成。本次到B01停止，不进入B02/B03/B04或v0.2。

## 初步开发完成时的工作区核对（历史快照）

分支和HEAD未变，暂存区无改动。git diff --check 退出码0；针对全部修改头文件和本交接说明的尾随空白检查通过。字节级范围检查确认仅4个头文件改变、仅新增本文件；10个结构体定义均与开工快照完全相同。仓库共12个文件（不含.git）。

实际 git status --porcelain=v1 --untracked-files=all：

```text
 M .gitignore
?? B01_INTERFACE_HANDOFF.md
?? include/kernel/proc.h
?? include/kernel/sync.h
?? include/kernel/syscall.h
?? include/uapi/abi.h
?? include/uapi/errno.h
?? include/uapi/syscall.h
?? kernel/proc.c
?? kernel/syscall.c
```

普通 git diff --stat 仍只显示原有 .gitignore 的 +3/-1；未跟踪文件的本次增量见上表及验证输出，未执行 git add。

## A/C 跨成员接口确认记录

确认来源：用户于2026-12-08转交的A/C正式回复。这里的“已确认”指方案或定义被接受，不代表实现、提交、链接或消费者测试已经完成。

| 项目 | 责任方 | 已确认内容 | 当前实际状态 |
|---|---|---|---|
| arch_irq_save/restore | A提供、B使用 | 原型、SIE保存恢复及编译器屏障；B负责嵌套计数和配对检查 | 待A实现并提交 |
| panic | A | `_Noreturn void panic(const char *msg)`；致命内部不变量诊断，不冒充普通用户错误处理 | 待A实现并提交 |
| trapframe/context | B定义、A适配 | 唯一结构、288/112字节、epc=32、a0=112均接受 | 待trap汇编实现与联调 |
| syscall_dispatch | B实现、A调用 | `void syscall_dispatch(struct trapframe *tf)`；A先增加一次epc | 正式提交仅含声明，真实分派待实现；遗留stub不纳入提交 |
| uaccess | A | uaccess_check/copyin/copyout/copyinstr及契约失败语义 | D2冻结声明，D3交付实现 |
| spinlock | B | v0.1交付真实spin_init/lock/unlock/holding | B02待实现 |
| mutex | B | v0.2实现真正可睡眠互斥；C在v0.1不调用lock/unlock | 延期至v0.2 |
| sleep/wakeup | B | v0.2与调度衔接；C在v0.1不调用 | 延期至v0.2 |
| proc_state | B定义、C消费 | C只读消费B定义的0至5映射，不另定义编号 | 公共映射已冻结 |
| dirent_v1 | B/C共同确认 | 用户结构字段与40字节大小保留；disk_dirent_v1独立为32字节 | 结构自身自然对齐歧义仍未解决 |

A确认的底层接口计划如下，B不代建文件：

```c
/* A: include/kernel/arch.h */
uint64_t arch_irq_save(void);
void arch_irq_restore(uint64_t flags);
/* A: include/kernel/panic.h; implementation: kernel/panic.c */
_Noreturn void panic(const char *msg);
```

save保存进入前的SIE状态并关闭本hart中断；restore只恢复SIE，不整体覆盖sstatus；实现包含必要的编译器屏障。函数已确认，但实际文件和实现commit未交付，不能据此宣称可链接。

C保证输出缓冲区对齐，不自动改变或解决dirent_v1结构体自身的自然对齐。abi.h字段、大小及现有对齐断言全部保持不变，不能把40字节大小确认写成整个ABI对齐已冻结。

### A的main构建交付与dev-B的关系

用户提供的A交付标识为`origin/main`上的`30ea74d`，内容包括Makefile、链接脚本、entry.S及经过验证的QEMU启动命令。**这些是A的main分支交付，不代表已经进入dev-B。**

本轮本地重新检查时，dev-B和本地origin/main都仍指向`9db7fa4`，本地不存在`30ea74d`对象；dev-B没有Makefile、链接脚本或entry.S。远程查询因SSH运行环境/DNS及HTTPS连接错误失败，尚不能独立复核A提交中的实际文件路径和完整QEMU命令。这里保留该证据缺口，不补写猜测的启动命令，也未fetch后合并或cherry-pick。

A确认的配置（成员报告，尚非B实测）：

```text
-march=rv64ima
-mabi=lp64
-mcmodel=medany
-msmall-data-limit=0
GCC 10.2.0; QEMU 6.2.0; OpenSBI v0.9; RV64 single hart
```

A已确认A扩展，但尚未完成AMO/LR/SC专项验证。B当前只有MSVC宿主C11静态验证，不把A报告的环境记为B完成的RV64编译/运行验证。

## B01正式提交范围与B02准备

授权提交清单为六个公共头文件、本文档及`.gitignore`。后者实际差异仅移除裸`kernel`规则并增加`/build/`、`kernel.elf`、`*.elf`，属于已批准的构建产物忽略规则修复；`*.img`与`*.o`不变。

`kernel/proc.c`和`kernel/syscall.c`是既有未跟踪草稿，继续保留但明确排除；`kernel/sync.c`不存在且本轮不创建。不能以本次正式头文件提交宣称proc或syscall实现已交付。提交时逐一列出路径，不执行`git add .`。

B02仅准备以下方案，未经后续批准不实施：

1. 取得A真实arch.h、panic.h、底层实现及对应commit，审查SIE语义和编译器屏障；聊天确认不能代替实现交付。
2. 在单hart私有状态中维护嵌套深度、最外层SIE保存值和配对检查；每次加锁进入保护，最后一次解锁才恢复原状态。
3. locked字段使用原子互斥操作，acquire加锁、release解锁；volatile不代替原子性。候选为GCC原子内建，最终以目标反汇编和无外部原子库依赖为依据。
4. 明确spin_holding的当前hart语义，在无持锁调度的单hart约束下校验持锁状态；检测重复加锁、非法解锁、计数下溢及初始化误用等可判定错误，调用统一panic诊断。
5. 按A确认的RV64IMA/LP64参数实际编译，并检查AMO或LR/SC及必要内存顺序；不得只以宿主编译替代目标验证。
6. 验证不同锁嵌套、原SIE开/关两种入口、最后解锁恢复、锁状态与错误诊断，再交C消费验证。C在v0.1不依赖mutex或sleep/wakeup。

真实mutex、sleep/wakeup、RR和生命周期仍归v0.2。B02源文件开发、目标编译与运行验收本轮均未执行。

正式推送只允许在远程origin/dev-B实际存在、远程无新增提交且可快进时进行；远程状态不可核实则停止推送。成功push后再按团队确认的阶段编号与成员B本阶段成功上传次数生成过程记录，不以本地commit冒充成功上传。

## 正式交付复核结果与实际阻塞

本轮重新执行上文Python验证脚本，实际退出码0，11个MSVC宿主C11语法检查单元全部通过；RV64编译、真实A/C链接与QEMU运行仍未执行。

| B01文件 | 本轮最终复核 |
|---|---|
| include/kernel/proc.h | 288/112字节、全部50个偏移断言、14项proc签名及0至5唯一映射通过 |
| include/kernel/sync.h | 7项声明和原结构保留；仅把IRQ状态说明更新为方案已确认、实现未交付 |
| include/kernel/syscall.h | 唯一分派原型、a7/a0至a5/a0约定和A增加一次epc规则通过 |
| include/uapi/abi.h | 字段类型/顺序、35项偏移、类型宽度通过；dirent对齐未决标记保留 |
| include/uapi/errno.h | 27个正值逐项匹配，无重复重编号 |
| include/uapi/syscall.h | 22个唯一编号和契约顺序匹配 |
| B01_INTERFACE_HANDOFF.md | A/C确认记录、已知/未决状态、A分支证据边界及B02依赖已归档 |

`.gitignore`差异仍严格为原有构建产物规则修复，没有混入其他改动；允许随7个B01文件一同提交。两份遗留kernel源文件继续未跟踪、未改动且不在提交命令中。

实际执行了以下提交前命令：

```powershell
git diff --check
git status --short
git diff --cached
git add -- .gitignore include/kernel/proc.h include/kernel/sync.h include/kernel/syscall.h include/uapi/abi.h include/uapi/errno.h include/uapi/syscall.h B01_INTERFACE_HANDOFF.md
```

`git diff --check`通过，初始暂存区为空。按授权清单执行git add失败，原始输出为：

```text
fatal: Unable to create 'D:/vmwareshare/project3331746-/.git/index.lock': Permission denied
```

当前执行环境不能写入该仓库.git目录，无法更新索引或当前分支。因此本轮**没有创建commit，提交hash不存在，实际提交文件为0；未执行push**。不尝试绕过权限、不修改仓库访问控制、不改用其他仓库冒充dev-B提交。

远程只读核实也失败：SSH首先出现MSYS NtCreateDirectoryObject权限错误，原生Windows SSH随后无法解析github.com；HTTPS既有代理连接失败，关闭代理的单次只读尝试仍报告getaddrinfo线程启动失败。没有改变remote URL或持久Git配置。远程origin/dev-B是否存在、有无新提交及能否快进均未核实，不能推送。

本地dev-B、main和本地origin/main记录仍为9db7fa4；用户提供的A main提交30ea74d未在本地，不能计算与它的实际提交差异或验证QEMU命令。未合并、cherry-pick、reset、clean或创建tag。

没有成功push，因此不生成成功上传过程记录、不递增次数。团队阶段编号与B本阶段上传次数尚待用户确认，不能自行把v0.1认定为第1阶段。本文仍是交接说明，不是上传记录。

