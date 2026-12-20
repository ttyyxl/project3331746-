# A/B第一阶段H1合并过程记录

日期：2026年12月10日

## 一、合并目的与范围

在主分支main上创建新的H1集成分支，合入成员A的A1分支和成员B第一阶段截止提交，建立双方第一阶段的共同基线。A2第二阶段成果继续保存在原分支，不纳入本次合并；本次没有合回main。

本报告依据成员A提供的Ubuntu虚拟机终端输出整理。测试由用户在虚拟机执行，报告编写环境未直接运行虚拟机测试。

## 二、环境与版本基线

仓库：`https://github.com/ttyyxl/project3331746-.git`

虚拟机仓库目录：`/home/lyx/projects/project3331746-`

| 对象 | 本次采用的提交或状态 |
|---|---|
| H1创建起点origin/main | c4e5061 |
| A第一阶段origin/A1 | 9773850（A1X7） |
| B第一阶段固定截止提交 | b434779 |
| A1合入H1后的提交 | 34d3199 |
| 最终A/B合并提交 | e159c3c |
| 最终合并提交的父提交 | 34d3199、b434779 |

测试平台沿用项目的单核RV64、QEMU virt、OpenSBI配置。具体工具版本及构建命令以归档日志为准。

## 三、实际合并步骤

开始时处于A2，工作区干净。执行fetch并核对远端main、A1、dev-B及分支清单，确认H1尚不存在。

执行：

```bash
git switch -c H1 origin/main
git merge --no-ff origin/A1 -m "merge: integrate A stage one into H1"
git merge --no-ff b434779 -m "merge: integrate B stage one into H1"
```

A1合入成功，无冲突。合入B第一阶段时出现四个冲突，保留现场，导出双方文件进行比较后处理，没有直接整仓覆盖。

## 四、冲突分析与解决

| 文件 | 差异与处理 |
|---|---|
| .gitignore | B版本包含A的原规则，并增加ELF产物忽略规则，采用B版本。 |
| include/kernel/proc.h | trapframe、context字段布局及静态断言一致；B新增已实现的地址空间绑定、解绑和内核栈访问器声明，采用B版本。 |
| include/kernel/sync.h | 类型和函数签名一致，B更新自旋锁实现状态及限制说明，采用B版本。 |
| include/kernel/syscall.h | 调用约定和函数签名一致，B更新基础分派实现状态说明，采用B版本。 |

执行git restore --theirs仅限上述四个已核对文件，再逐项git add标记解决。后续未合并路径检查无输出。

暂存检查另发现B_PHASE1_PROGRESS.md五行行尾空格，清理后重新暂存。原始测试日志包含CRLF及工具输出空格，保留内容，通过限定路径属性处理：

```gitattributes
docs/evidence/H1_AB_STAGE1/**/*.log -text -whitespace
```

最终git diff --cached --check无输出。

## 五、真实接口缺口与最小补齐

normal和aspace模式编译通过，但接口检查发现：A1尚未提供B绑定代码依赖的as_trapframe()。普通启动构建未链接kernel/proc.c，因此编译成功不能证明A/B绑定已经可链接。

本次在include/kernel/mm.h声明、mm/aspace.c实现：

```c
struct trapframe *as_trapframe(struct aspace *as);
```

语义：NULL输入返回NULL；其他输入必须为有效、存活的地址空间对象。返回借用指针，生命周期到as_destroy()结束，不转移所有权，不承诺识别任意伪造指针。

新增tests/h1_bind_selftest.c，链接H1当前真实A页分配器、页表、地址空间及B进程、自旋锁源码，不链接地址空间测试替身。B私有预留/释放接口只作为测试夹具使用，测试没有直接修改PCB字段。

测试执行16轮：进程预留、内核栈访问器、真实地址空间和用户页创建、绑定后借用指针对应关系、NULL参数拒绝、重复绑定拒绝、第二进程重复所有权拒绝、替换拒绝后调用方回收备用对象、解绑与重复解绑、释放进程、空闲页数恢复。

结果：nm -u无输出；QEMU输出`H1 real A/B binding and rollback: 16 cycles PASS`。这不代表调度器或用户态运行已实现。

## 六、测试启动器问题定位与修复

### 1. 首次完整验收

输出目录：build/h1-b-full-01。

宿主测试、A启动快照检查、A分配器快照检查和内核栈RV64测试通过。进程/同步/syscall目标case 0通过，原子acquire/release顺序检查通过；case 1被判失败，后续case及用户ELF检查未运行。

串口日志显示`PANIC: spin_lock: recursi`后QEMU立即终止。启动器发现PANIC:前缀即停止进程，导致预期的完整诊断行未采集完。严格匹配没有放宽。

### 2. 修复与中间失败

修改tests/runner.py：发现PANIC后继续采集到诊断换行，最多等待0.5秒，并受整体超时约束，保持PANIC优先。新增分段PANIC行和无换行有界采集两项宿主测试。

首次补丁的换行转义错误导致新增断言失败。build/h1-b-full-02在宿主测试失败后停止，目标项目实际未运行。随后将换行判断和断言改为bytes([10])，启动器11项宿主测试全部通过。

### 3. 最终完整验收

使用新目录build/h1-b-full-03重新验收，保留前两次失败材料，没有覆盖或改写为通过。

## 七、验收命令与结果

### A构建及内存运行

```bash
make MODE=normal
make MODE=aspace
timeout 5s qemu-system-riscv64 -machine virt -bios default -m 128M -smp 1 -nographic -kernel build/aspace/kernel.elf
```

两种模式编译通过；aspace运行输出用户映射、分配回滚、copy、深复制、复制回滚、heap、内存统计和生命周期检查通过，最终输出Early platform interfaces: OK。

### B固定依赖快照与完整验收

```bash
python3 -B tools/prepare_b_selftest.py --out build/h1-a-boot-snapshot-01
python3 -B tools/prepare_a_memory_snapshot.py --out build/h1-a-memory-snapshot-01
python3 -B tools/b_acceptance.py --target --a-root build/h1-a-boot-snapshot-01 --m-root build/h1-a-memory-snapshot-01 --out build/h1-b-full-03
```

快照分别读取A的cbc45c5启动/IRQ相关源码和30d2ce9分配器源码，不修改H1生产源码。

| 最终验收项 | 结果 |
|---|---|
| 启动器专项宿主测试 | 11项通过 |
| B宿主Python测试 | PASS |
| 内核栈宿主测试 | PASS |
| A启动固定快照检查 | PASS |
| A内存固定快照检查 | PASS |
| 内核栈RV64/QEMU | PASS |
| 进程/同步/syscall RV64/QEMU六组case | PASS |
| 用户ELF check/inspect/embed | PASS |
| B汇总host_status、target_status、overall_status | 均为PASS |
| H1当前真实A/B绑定与回收 | 16轮PASS |

预期PANIC用例通过表示精确诊断符合要求，不表示被诊断的未实现功能已完成。用户ELF通过构建和静态检查，不代表已经进入U模式执行。

## 八、证据与交接材料

- 仓库交接说明：docs/handoff/H1_AB_STAGE1.md。
- 统一证据：docs/evidence/H1_AB_STAGE1/。
- B最终验收原始目录：build/h1-b-full-03/。
- H1真实绑定镜像：build/h1-bind/kernel.elf。
- 绑定归档：h1-bind-run.log、h1-bind-result.json，含运行命令、ELF及相关源码SHA256。
- B归档：构建/串口日志、结果JSON、反汇编、未定义符号检查和来源清单等。
- 中间失败材料：build/h1-b-full-01/、build/h1-b-full-02/，保留于虚拟机build目录，不宣称已纳入Git证据归档。

归档未加入ELF或磁盘镜像。固定快照验收与当前源码真实绑定测试分别记录，不能互相替代。

## 九、提交与远端核验

完成冲突检查和暂存检查后执行：

```bash
git commit -m "merge: integrate A1 and B phase one with verified binding"
git --no-pager log -1 --format="%h %s%nParents: %p"
git -c http.proxy=http://192.168.163.1:6234 push -u origin H1
git status
git branch -vv
```

实际结果：合并提交e159c3c，父提交34d3199和b434779；远端新建H1，设置跟踪origin/H1。git status显示与origin/H1同步、工作区干净。

最终分支核对：

| 分支 | 用户终端显示的提交 |
|---|---|
| A1 | 9773850 |
| A2 | a218546 |
| H1 | e159c3c |
| main | c4e5061 |

main没有因本次操作更新。A1、A2及B原分支保留。

## 十、合并结论与限制

A/B第一阶段源码已合入H1并推送，四处冲突完成审查解决，最小访问器缺口补齐，真实地址空间绑定和B模块验收通过。H1可作为双方第一阶段共同集成基线。

默认内核启动尚未链接全部B模块，真实绑定在独立目标镜像中验证；本次不是完整用户态、调度器或文件系统联合运行验收。未包含A2第二阶段功能，没有承诺上下文切换、RR、fork/exec/wait/exit、sleep/wakeup或用户ELF执行已经完成。

本过程包含AI辅助差异审查、补丁与测试命令编写，实际执行、原始输出和提交由用户在虚拟机完成；后续按赛事要求留存辅助记录。
