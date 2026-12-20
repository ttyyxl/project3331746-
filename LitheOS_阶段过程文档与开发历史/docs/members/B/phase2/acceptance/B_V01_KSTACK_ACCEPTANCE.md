# B v0.1 内核栈：Ubuntu RV64 最终证据审查

日期：2026-12-08（Asia/Shanghai）。本报告为本轮新增，保留之前的开发草稿及NOT_RUN历史。

## 1. 实际版本与验收结论

仓库D:\vmwareshare\project3331746-，Ubuntu共享路径/mnt/hgfs/vmwareshare/project3331746-。当前dev-B及本地origin/dev-B均为38c9fa18c1bea8b3e12f205945ce424f2a567200；实现仍在未提交工作区。

已核验build/b-kstack-rv64-ubuntu-01的全部43个文件（含10份A导出文件、4个ELF），以及当前生产源码、测试脚本和公共头。证据支持：B内核栈资源管理在真实RV64
GCC/QEMU、A实际页分配器和B实际自旋锁的隔离构建中通过4个场景。不是宿主桩测试，不是完整团队内核集成，不证明用户态或换栈执行已经打通。

发现交付边界问题：现有测试还包含SYS_EXEC占位回归，因而链接未提交kernel/syscall.c；该文件不是内核栈生产实现的必要依赖。用户本轮明确排除无关syscall，因此不能不说明就混入。已提出将这项无关测试拆除、再做纯内核栈目标复测的建议，等待处理决定。当前未擅自修改已验证源码或测试。

## 2. 四个case具体内容

每个case都先执行完整资源测试：32槽分配、页清零、基址4096对齐、top非零/16对齐/等于base+4096、页/PID唯一、满表拒绝、快照、释放归还、槽位重用、NULL/非法指针/空栈/伪造栈字段拒绝、真实页分配器耗尽、ENOMEM回滚、无残留EMBRYO、无页泄漏、恢复后PID差2。还附带SYS_EXEC=-ENOSYS且epc不变检查。

| case | 资源测试之后的行为               | 实际串口证据                                                                  | 审查结果       |
|------|----------------------------------|-------------------------------------------------------------------------------|----------------|
| 0    | 正常结束测试并停驻               | B_KSTACK resource/alignment/OOM/reuse: PASS；B_KSTACK_SELFTEST: PASS；无PANIC | PASS           |
| 1    | 对地址1的非法proc指针调用release | 唯一PANIC: proc_release_slot: invalid reservation，无最终成功标记             | PASS，预期诊断 |
| 2    | 合法预留、释放后再次释放         | 唯一PANIC: proc_release_slot: invalid reservation，无最终成功标记             | PASS，预期诊断 |
| 3    | 在EMBRYO保留非空aspace字段后释放 | 唯一PANIC: proc_release_slot: resources still owned，无最终成功标记           | PASS，预期诊断 |

current进程释放、PID上限、内部busy抢入、真实所有权base的UINT64溢出分支没有注入测试，不宣称覆盖。测试写入新栈首尾有效字节，但没有实际在新栈上运行C调用链。

## 3. 编译、链接与QEMU证据

- gcc-version.log：riscv64-unknown-elf-gcc 10.2.0。
- qemu-version.log：QEMU 6.2.0。
- commands.json：4条真实GCC编译链接命令，rv64ima/lp64/medany/msmall-data-limit=0、freestanding、O2、nostdlib/static，4组readelf/objdump/nm，4条QEMU
  virt/default BIOS/128M/单hart命令。
- 所有case-build.log为空，是编译器成功时无输出；不能仅用空日志认定通过，结合脚本严格returncode检查、实际ELF和后续命令核实。
- 4个ELF均直接解析确认为ELF64、小端、ET_EXEC、Machine=RISC-V；入口0x80200000，readelf显示RX/RW两个LOAD段。
- 4份case-undefined.log均为空；反汇编含page_alloc/page_free、proc_kstack_top/reserve/release和spin_lock/unlock实体。
- 运行日志含OpenSBI
  v0.9、单hart、S-mode入口，实际QEMU执行资源断言及预期panic，随后由Python在有界时间主动SIGTERM。status.exit=0表示被终止QEMU的结果，不是用户程序正常退出证明。
- runner要求bounded_stop及资源标记；正常case禁止PANIC，错误case要求唯一精确PANIC且没有最终成功标记。构建、检查或标记失败会抛错，停止后续case；本次没有发现被忽略的实际失败。
- 没有map文件：命令没有-Wl,-Map选项。不能声称已经检查map；本轮用链接命令、ELF及反汇编验证实际输入与符号。

| ELF       | SHA256（与status.json实际匹配）                                  |
|-----------|------------------------------------------------------------------|
| case0.elf | f90a83937d7331c55879b6d3b9adf29fcbc697bd5de94c34780ee63cafaeed89 |
| case1.elf | 648a97890bc337ee93cc71f708a7263bb673f4601988871c5d83112c864a6e2b |
| case2.elf | 77040e1fa0e59bbe834efe82d00e799a30bf448bdd429f555d700fde8ee3dd45 |
| case3.elf | 895c9c9bfeb91b198ad59884effa87fa3e8423a2cfbb7767847aa88e2eac8220 |

## 4. A分配器与源码审查

A来源30d2ce9552820f15dc0f17b236c06c8c95f05336。source-manifest的10份A文件既匹配导出文件hash，也逐字节匹配git
show对象；7份B文件hash与当前工作区完全一致。kernel/proc.c使用公开mm.h/page_alloc/page_free，不复制A私有实现。真实目标命令选入a-source/mm/page.c，未选入host_support.c。

proc预留：锁内UNUSED→EMBRYO并消耗PID；busy保护构造中槽；锁外page_alloc；失败清回UNUSED、输出NULL但不回退PID；成功持有一页4096字节。释放先检查合法表项/EMBRYO/非current/无其他资源/所有权，再摘除并在锁外page_free，最后清槽。反汇编调用顺序也确认unlock→page_alloc/free→lock。A分配器自身只保存恢复IRQ状态，不获取B表锁。

proc_kstack_top只接受真实表项和匹配的私有持有页；检查非UNUSED/非busy、页对齐和加法溢出；返回one-past-end，NULL/非法/无可用栈返回0。返回地址借用，调用者保证期间不回收，不得递归持table_lock调用。没有guard
page。

spin.c为真实必要依赖，因为表初始化/预留/查询/释放都调用spin接口；不能以测试桩替代后提交。反汇编获取为amoswap.w.aq，释放为fence
iorw,ow后amoswap.w；有真实IRQ保存恢复调用。这里只完成栈路径所需的锁集成，不把它当成全部锁专项（SIE开入口、嵌套三锁等）均已执行。

PCB/trapframe/context的字段文本与B01提交逐项相同，公共结构布局没有变化；新增的公共函数只有proc_kstack_top。errno、syscall编号、UAPI未修改。

## 5. A/C可消费接口

声明include/kernel/proc.h，实现kernel/proc.c：

``` c
uint64_t proc_kstack_top(struct proc *p);
struct aspace *proc_aspace(struct proc *p);
struct trapframe *proc_trapframe(struct proc *p);
```

top为真实base+4096，非零时16字节对齐；0不是合法SP，A必须拒绝。当前页面地址在未启用分页S-mode下可访问；后续内核映射由A保证。内核栈归B进程持有，脱离该栈后才允许回收；当前release仅用于无其他资源的非current
EMBRYO。

两个旧访问器仍从PCB读借用指针，目前aspace/TF仍NULL。真实exec仍NOT_IMPLEMENTED，不能把未来成对替换的约定写成已经完成。还需A公开TF取得接口、分页/trap/用户返回路径，才能真实运行进程。

C可运行隔离资源测试，不直接调用B私有构造接口作为新增公共ABI。没有可睡眠mutex、sleep/wakeup或完整生命周期。

## 6. 候选交付范围与排除项

必需生产文件：include/kernel/proc.h、kernel/proc.c、kernel/proc_internal.h、kernel/sync.c。sync.h只有已有注释差异，可随同步实现说明纳入；不改变其结构或原型。

测试候选：tests/proc_kstack_selftest.c、tests/proc_kstack_host_support.c、tests/run_proc_kstack_tests.py，但当前仍依赖非栈SYS_EXEC回归，需要先解决边界再冻结。旧tests/Makefile和kernel_selftest.c涉及此前完整锁/分派测试，本次不自动纳入。kernel/syscall.c、其头注释修改、user/、旧实验报告及A/C源码均不混入。

交接报告：本报告及必要接口说明。原build日志不覆盖；最终提交前可归档精确证据文本/清单，不把ELF或导出的A源码复制为B生产源。

## 7. Git交付实际状态

尚无新增commit、尚无push，暂存区为空。用户授权本次验收通过后提交至dev-B，不需要再请求相同授权；但测试边界冲突尚需处理，不能提交一个无法独立复现且依赖被排除文件的包。

实际远程核实：git ls-remote origin refs/heads/dev-B因MSYS SSH
NtCreateDirectoryObject访问错误失败；指定原生SSH的Git调用仍在shell启动时失败。未修改remote或永久Git配置，未推main、未合并A1、未force。不能用本地origin/dev-B缓存代替最新远程状态。

建议提交说明：feat: add v0.1 process kernel stack ownership and
accessor。当前无commit hash，不生成成功上传次数或正式编号记录。

## 8. 下一步及复现

用户实际运行入口已核实：

``` bash
python3 -B tests/run_proc_kstack_tests.py --mode rv64 --out build/b-kstack-rv64-ubuntu-01
```

这是已执行的历史命令，不得覆盖该目录。若拆除无关syscall测试依赖，必须使用新目录复测；保留本次完整证据用于对比，不把测试工程变更自动当作已通过目标验证。

生产栈代码在本次证据范围内验收通过；完整v0.1尚有正式构建接入、公共TF获取、用户返回、其他真实消费者验证等未完成。完整exec、fork/wait、RR、mutex、sleep/wakeup均不在本轮实现范围内。

## 9. 纯内核栈测试拆分增量（2026-12-08）

用户已明确批准方案1。前文第1–8节记录的是旧测试工程及旧Ubuntu证据；其中“7份B源码与当前工作区一致”只对当时快照成立，新测试源码已按下述范围变化，不能套用旧证据作为新版目标验收。

本轮仅修改两个测试文件：

- tests/proc_kstack_selftest.c：移除syscall.h包含、构造trapframe及SYS_EXEC占位检查；四个栈资源/错误诊断场景、断言和成功标记保持。
- tests/run_proc_kstack_tests.py：从编译链接输入和B源码哈希清单移除kernel/syscall.c。

生产kernel/proc.c、kernel/sync.c、kernel/syscall.c及所有公共结构/UAPI没有改变。kernel/syscall.c实际SHA256仍为c2204873dd42b1f62f91db58548b9e223e8083e6e866706fe6afabc90bdc0c7a，SYS_EXEC仍-ENOSYS，NOT_IMPLEMENTED。新版两个测试文件不含kernel/syscall.c、syscall_dispatch、SYS_EXEC或syscall.h依赖。

新版rv64输入仍为B
proc.c、sync.c和proc_kstack_selftest.c，以及A精确30d2ce9的entry.S、irq.c、uart.c、panic.c、mm/page.c；host_support.c仅在显式host模式使用，不进入rv64。没有复制A生产实现到B目录，没有替换真实分配器或自旋锁。

实际本地验证：在VS x64环境执行python -B tests/run_proc_kstack_tests.py
--mode host --out
build/b-kstack-pure-host-20261208-01，case0–3均PASS，退出0。该结论仅限宿主桩；新版本Ubuntu
RV64编译、链接和QEMU仍待执行/复核。Windows当前没有可用Ubuntu终端入口（WSL未安装，Codex终端读取失败），已请用户在共享仓库执行：

``` bash
python3 -B tests/run_proc_kstack_tests.py --mode rv64 --out build/b-kstack-rv64-pure-ubuntu-01
```

目录必须全新；若已存在改新名，不覆盖原build/b-kstack-rv64-ubuntu-01。旧43份文件的SHA256已在拆分前记录，结束时再次对比。目标复测完成后须核查新版manifest不含syscall.c、命令含真实A
page.c/B
sync.c、不含host_support.c、四份ELF/hash/undefined/disassembly及串口预期，再更新最终结论并提交。用户对通过验收后本地commit的授权已经具备，不再次请求相同批准；当前不提前提交。

### 独立工作包精确候选清单

1.  include/kernel/proc.h
2.  include/kernel/sync.h
3.  kernel/proc.c
4.  kernel/proc_internal.h
5.  kernel/sync.c
6.  tests/proc_kstack_selftest.c
7.  tests/proc_kstack_host_support.c
8.  tests/run_proc_kstack_tests.py
9.  B_V01_KSTACK_ACCEPTANCE.md
10. B01_INTERFACE_HANDOFF.md

sync.c是proc表锁的实际链接依赖。sync.h只纳入已存在的相关实现状态注释，结构和函数声明不变。proc.c原为未跟踪文件，提交会包含其当前基础骨架及明确未实现诊断，不新增v0.2功能。kernel/syscall.c及其头、user/、旧tests工程、其他工作包报告和A/C生产代码全部排除并留在工作区。

以下是目标验收通过后使用的精确命令，不是本轮已经成功执行的记录；执行前仍需确认dev-B、HEAD和暂存区没有他人新增内容：

``` bash
git diff --check
git status --short --branch
git diff --cached --name-only
git add -- include/kernel/proc.h include/kernel/sync.h kernel/proc.c kernel/proc_internal.h kernel/sync.c tests/proc_kstack_selftest.c tests/proc_kstack_host_support.c tests/run_proc_kstack_tests.py B_V01_KSTACK_ACCEPTANCE.md B01_INTERFACE_HANDOFF.md
git diff --cached --check
git diff --cached --stat
git diff --cached
git commit -m "feat: add v0.1 process kernel stack ownership and accessor"
```

本地commit不依赖远程连通。commit后再核实远程dev-B是否可快进；远程仍失败则保留本地commit并报告，不改remote、不force、不推main。若当前执行器不能写.git，须如实报告具体失败，不伪造commit。

## 10. 2026-12-10 Ubuntu 统一验收中的纯内核栈最终复测

> 本节是 `build/b-phase1-acceptance-20261210-02`
> 的最新证据。前文第9节中“新版 Ubuntu RV64
> 待复测”的状态是历史记录；本节记录该复测完成后的结果。

### 10.1 实际结果

证据目录：

`build/b-phase1-acceptance-20261210-02/kstack-rv64/`

`summary.json`：

- mode：`rv64`
- cases：`PASS, PASS, PASS, PASS`
- result：`PASS`

四组均在 QEMU 6.2.0 上执行，case0 输出
`B_KSTACK_SELFTEST: PASS`；case1–3
分别触发预期的非法预留、重复释放和资源仍被持有诊断。每组均有独立
build/run/status 日志。

### 10.2 真实依赖与测试边界

`commands.json` 中每组 RV64 GCC 编译输入均包含：

- B：`kernel/proc.c`
- B：`kernel/sync.c`
- B：`tests/proc_kstack_selftest.c`
- A 快照：`mm/page.c`、`entry.S`、`irq.c`、`uart.c`、`panic.c`
  和链接脚本。

没有链接 `kernel/syscall.c`，没有链接
`tests/proc_kstack_host_support.c`，没有将 A
的页分配器替换为宿主测试桩。编译参数使用
`-ffunction-sections -fdata-sections` 和
`-Wl,--gc-sections`，只剔除本专项不调用的地址空间绑定函数，避免把无关 A2
符号拖入纯内核栈测试。

`source-manifest.json` 记录并核验 A 侧 10 个文件、B 侧 7 个文件的
SHA256。四组 `case*-undefined.log`
均为空；四组构建日志、串口日志、ELF、反汇编和命令清单均保存在该目录。

### 10.3 四个场景

| Case | 测试内容                                   | 原始串口判定                                                             |
|------|--------------------------------------------|--------------------------------------------------------------------------|
| 0    | 分配、清零、对齐、耗尽回滚、释放及槽位重用 | `B_KSTACK resource/alignment/OOM/reuse: PASS`、`B_KSTACK_SELFTEST: PASS` |
| 1    | 非法进程/预留指针释放                      | 预期 `proc_release_slot: invalid reservation`                            |
| 2    | 重复释放                                   | 预期 `proc_release_slot: invalid reservation`                            |
| 3    | 仍持有地址空间等资源时释放槽位             | 预期 `proc_release_slot: resources still owned`                          |

负向场景的 PASS 表示精确预期诊断被触发，不是把 PANIC 当作普通成功退出。

### 10.4 A/B 源码匹配

`source-manifest.json` 的 A 源码基线为
`30d2ce9552820f15dc0f17b236c06c8c95f05336`。A
启动和内存快照另由统一验收中的
`check-a-boot-snapshot.log`、`check-a-memory-snapshot.log`
再次核验，分别匹配 8 个和 2 个文件。

当前 ZIP 中 `kernel/syscall.c` 的 SHA256 为：

`27cb14bbc508c08edbe5ac096a74fdcd0e78076312ea7bc544c20aa90400e750`

该文件不是纯内核栈 RV64 编译输入；其 `SYS_EXEC` 分支仍将返回值设置为
`-ENOSYS`。本节不把它列为栈专项修改。

### 10.5 结论

B v0.1 内核栈资源管理的纯 RV64/QEMU 专项复测通过。真实 A 页分配器和 B
自旋锁被链接；未使用宿主栈支持桩、未链接无关
syscall、未覆盖历史测试目录。

该结论仅覆盖内核栈资源管理及其分配器/锁依赖，不证明真实上下文切换、完整用户栈执行、U-mode、调度器或进程生命周期已经实现。
