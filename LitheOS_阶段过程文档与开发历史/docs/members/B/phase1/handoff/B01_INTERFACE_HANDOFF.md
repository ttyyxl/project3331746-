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

## A 第一阶段内存管理交付与 B 依赖更新

2026-12-08增量记录：用户通知A已在30d2ce9交付用户映射、copy系列、深复制、堆调整与统计，交接文档为docs/handoff/A_STAGE1_MEMORY.md，证据目录为docs/evidence/A_stage1_upload7/；新增as_heap_init(as, elf_end)。上述属于A交付声明，不计为B贡献或B消费者验证。

本轮实际本地origin/A1仍是25db4f1，30d2ce9对象不存在；git fetch origin A1因.git/FETCH_HEAD Permission denied失败。祖先检查和增量diff返回128，不能判断新旧提交关系。新文档与evidence尚未读取，不能沿用旧版代码推断新版实现状态。

详见B_A_STAGE1_DEPENDENCY_AUDIT.md受阻初稿。待取得真实对象后逐项核对函数实现、调用点、软件/RV64/QEMU证据、普通内核构建源清单及as_heap_init调用顺序。其返回类型、elf_end定义与对齐、栈顺序、重复调用和失败规则当前均不冻结。

B的PCB仍持有A私有aspace指针，完整用户运行仍需分页/trampoline/trap及上下文返回等依赖；不能将A所述aspace测试模式当成生产目标已可链接。当前不调整B ELF加载代码、不复制A内存源码或修改A Makefile，不改变B锁所有权和公共布局。

本轮没有重做Ubuntu memset源码修复、失败停止机制或17/17宿主测试；修复后的B目标编译、原子反汇编、QEMU和用户ELF测试仍为NOT_RUN。保留所有历史段落，新增审查不覆盖此前记录。未merge/cherry-pick或commit/push。


### 取得真实提交后的审查更新（2026-12-08）

上面的 fetch 受阻段保留为历史。用户手工获取对象后，本轮已实际读取 30d2ce9552820f15dc0f17b236c06c8c95f05336 的交接文档、全部15份 evidence 文件、内存实现和测试。25db4f1 是其祖先（git merge-base 检查退出0）；增量23文件、+1695/-14。当前 origin/A1 为9773850，仅在该代码提交后补充了A第7次上传过程记录；该记录也已读取。B仍在dev-B，HEAD为38c9fa18c1bea8b3e12f205945ce424f2a567200，没有接入A分支代码。

| 依赖 | 新的真实状态 | B消费边界 |
|---|---|---|
| as_create/destroy/satp、map/unmap | A已有实现及非激活地址空间自测 | as_satp仅编码，不启用分页；不表示进程可运行 |
| uaccess_check、copyin/out/instr | A已有实现，跨页/权限/溢出/失败路径有QEMU自测标记 | 要求aspace有效、映射稳定、内核缓冲有效和物理内存可访问；普通目标尚未全部链接 |
| as_clone | 深复制用户页/权限/用户寄存器和堆字段，失败回滚 | kernel_*不复制；没有trampoline适配，不等于B fork |
| as_heap_init / resize | A已有实现及堆自测 | elf_end最终PT_LOAD定义和加载顺序仍待A/B正式确认 |
| mem_stats | page.c中实现，A普通模式已选入 | 只接内核指针；未来B使用临时结构及copyout |
| TF公共取得方式 | A私有aspace持有TF，尚无公共借用访问器 | B不能读取A私有结构，需A/B确认公共通道 |
| B真实spinlock | B原实现保留 | 本次内存交付不替代B的RV64编译/原子检查/QEMU测试 |

as_heap_init实际原型为 int as_heap_init(struct aspace *as, uint64_t elf_end)。它要求有效、未激活且未初始化堆的地址空间，ELF映射后、堆使用前调用一次；自行向上页对齐，heap_start=brk=对齐后的起点，上限0x3fffb000。重复初始化或越界返回-EINVAL，堆候选区已有映射返回-EEXIST，检查失败不改变堆字段。没有heap_end/heap_limit私有字段。源码允许栈在堆扫描范围外预先存在，但未冻结最终栈/guard装配顺序。尚无实际B ELF加载器或消费者调用；不能把blob末地址或仅16字节对齐的_end直接当成已确认elf_end。

A的aspace-run.log包含映射、OOM回滚、copy、clone、heap、stats及生命周期OK，运行环境为OpenSBI v0.9、RV64单hart、S-mode QEMU。aspace-build.log只有“Nothing to be done”；其他六模式有GCC命令。A后继上传记录说明脚本观察15秒后主动终止，并明确脚本未归档、amend后未重测。证据支持软件页表自测运行，不能推导最终commit干净重编译、硬件分页隔离、真实U-mode或B独立复现通过。

统一内核需要显式对齐A的page/pt/aspace/uaccess与B的proc/syscall/sync源清单，且每个符号/入口只选一份。A普通Makefile仅含page，完整地址空间仅在aspace模式；B tests仍固定CBC平台快照，不可仅替换A_ROOT冒充接入。不得复制A私有内存实现进B目录或修改A Makefile规避问题。

详细接口/测试对应表、证据清单、as_heap_init待确认问题、构建接入方案和Ubuntu待执行命令见B_A_STAGE1_DEPENDENCY_AUDIT.md。本轮仅修改这两份B文档；不修改已有memset修复、生产源或冻结ABI，不执行merge/cherry-pick/commit/push。B修复后的RV64编译、原子反汇编、QEMU及用户ELF验证仍为NOT_RUN，宿主17/17只保留为历史记录。dirent_v1自然对齐歧义未因本次交付解决。

## v0.1 进程内核栈接口增量（2026-12-08，目标验证待执行）

本节为B本轮实际增量，保留前面的历史状态。公共头include/kernel/proc.h新增uint64_t proc_kstack_top(struct proc *p)，既有proc_aspace/proc_trapframe签名及借用指针语义不变。

- 成功预留EMBRYO现在调用A公开page_alloc取得一页4096字节内核栈；没有地址空间/用户上下文，不可调度。
- 栈顶为真实持有页的base+4096，表示one-past-end；检查所有权、对齐和加法溢出。NULL、外来指针、UNUSED、构造/释放中、无栈或字段不一致返回0；A必须检查非零后才能用作SP。调用者保持资源存活，不持B表锁调用。
- 私有所有权及busy记录不改变PCB/trapframe/context公共布局。分配/释放均在table_lock外；OOM清回UNUSED，PID不回退；release只接受非current、其他资源已清理的合法EMBRYO，不在该栈上运行时回收。
- 栈没有guard page。一页仅为v0.1资源基础选择，未验证完整调用链栈容量；当前物理地址在未启用分页的S-mode可访问，分页后的映射需A保证。
- aspace/TF访问器继续读取当前PCB字段，当前尚未绑定。A的TF由其aspace管理，B不直接读取私有结构或重复释放。未来exec须成对更新两个指针；本轮SYS_EXEC仍-ENOSYS，NOT_IMPLEMENTED。

给A：上述接口已有源码和宿主桩证据，但RV64编译、链接及QEMU仍NOT_RUN，不能宣称已通过用户返回联调。还需A公共TF取得接口和arch_user_return真实交付。

给C：公共头及现有访问器可用于编写消费者；不要依赖PCB偏移。预留/释放仍是B私有构造辅助，不扩大C公共生命周期ABI。本轮不提供mutex、sleep/wakeup或完整进程运行能力。

宿主MSVC实际编译链接后4个资源/错误诊断场景PASS，原有工具17/17 PASS；使用的分配器和锁是明确标注的测试桩，不是A分配器或B原子锁验收。A30d2ce9精确源码导出与字节匹配通过，但目标入口因缺RV64编译器停止。详情、原始日志索引及Ubuntu命令见B_V01_KSTACK_REPORT_DRAFT.md。

独立目标入口：python3 -B tests/run_proc_kstack_tests.py --mode rv64 --out build/b-kstack-rv64-ubuntu-01。必须使用全新目录；通过后再评审反汇编、A真实页分配器/B真实sync运行结果。没有合并、cherry-pick、commit或push，本轮停在v0.1等待审查。

## 纯内核栈独立交付准备（2026-12-08）

用户已批准移除无关syscall测试依赖。新版tests/proc_kstack_selftest.c和run_proc_kstack_tests.py已不再包含SYS_EXEC测试或链接kernel/syscall.c；生产syscall文件完全保留，exec仍NOT_IMPLEMENTED。四个栈场景未删减，宿主桩复测4/4 PASS（build/b-kstack-pure-host-20261208-01）；纯栈RV64复测等待Ubuntu新目录build/b-kstack-rv64-pure-ubuntu-01，不能把旧混合测试的4/4直接转记为新版通过。

A可据include/kernel/proc.h的proc_kstack_top约定继续开发：真实4096字节栈的one-past-end地址，非零时16字节对齐，0表示无可用栈，调用者保证资源存活。生产栈代码与旧RV64通过版本相同；新版独立交付测试尚待目标证据核实。proc_aspace/proc_trapframe仍返回PCB借用指针，本轮没有exec、用户返回或地址空间绑定实现。

独立包需要kernel/sync.c作为真实表锁依赖，但不需要kernel/syscall.c、user/或旧完整测试工程。精确10文件候选清单和验收后git add/commit命令见B_V01_KSTACK_ACCEPTANCE.md第9节。未修改A/C代码、未合并A1；目标复测通过后沿用既有授权本地提交，远程失败不强推或更改remote。

## v0.1 进程地址空间绑定接口增量（2026-12-08）

B 侧新增：
```c
int proc_bind_aspace(struct proc *p, struct aspace *as);
int proc_unbind_aspace(struct proc *p);
```

`proc_bind_aspace()` 只接受有有效内核栈、未绑定资源的非 current `EMBRYO`，并拒绝同一个 aspace 被第二个进程重复持有。成功时在同一进程表临界区内成对发布 `p->aspace` 与 `p->trapframe`；aspace 所有权转交进程，TF 仍由 A 的 aspace 持有。失败时不转移所有权，调用者负责 `as_destroy(as)`。`proc_unbind_aspace()` 仅用于未激活 EMBRYO 的构造失败回滚：销毁期间保留 pair 并置 busy，锁外调用 `as_destroy()`，完成后成对清空 PCB 指针，再调用 `proc_release_slot()`。不允许 B 单独释放 TF，也不读取 A 私有 aspace 字段。

**待 A 交付的最小公共依赖：**
```c
struct trapframe;
struct trapframe *as_trapframe(struct aspace *as);
```
建议放入 A-owned `include/kernel/mm.h`，实现于 `mm/aspace.c`。返回 A-owned trapframe 的借用指针，生命周期截止 `as_destroy(as)`。B 当前 `kernel/proc.c` 以局部 extern 声明该符号；统一内核真实链接须等待 A 提交实现。测试桩不代表真实 A getter 已通过。

A 的 `arch_user_return()` 应负责设置 `kernel_satp/kernel_sp/kernel_trap/kernel_hartid` 等特权字段；B 负责用户寄存器。当前不实现 exec 地址空间替换、RUNNABLE/current 发布、调度或 U-mode 运行。`SYS_EXEC` 仍 `-ENOSYS`。

本轮宿主回归 22/22、`kernel_selftest.c` CASE 0–5 严格警告语法检查 6/6、内核栈宿主 case 0–3 通过，`git diff --check` 通过。RV64 编译/链接/QEMU 及 A 真实 aspace getter 联调仍 NOT_RUN/BLOCKED。详见 `B_V01_PROCESS_ASPACE_BINDING_REPORT_DRAFT.md`。
