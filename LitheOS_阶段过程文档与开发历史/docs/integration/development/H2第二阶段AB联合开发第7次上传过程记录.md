# H2第二阶段AB联合开发第7次上传过程记录

## 固定版本及上传结果

- 分支：H2；远程：GitHub origin。
- 上一固定版本：099c8604baf6e01babff9aed95c3f9670ab61e48（H2X6）。
- 本次功能提交：46492db71cb1a1cae515fc41578b0ee0459d7d89。
- 提交说明：feat: integrate B exec core with independent RV64 validation。
- B审查版本：258e26995cc3a98d3ec2f97d45dd3efa3e2b8ccb；功能提交短哈希：c61638e。
- 普通推送成功，Ubuntu终端确认HEAD与origin/H2完全一致。
- 提交统计：73 files changed, 3825 insertions(+), 9 deletions(-)。

## 集成方式和实现范围

从B固定版本选择19个实现、测试和交接文件，以补丁方式集成。
未合并B分支，未带入B个人上传过程记录。
proc_exec_commit在进程表锁内成对替换当前RUNNING进程的地址空间和TrapFrame。
proc_exec_image先快照旧用户argv，再复用A的as_load_elf构建候选空间及用户栈。
构造失败销毁候选空间并保留旧绑定；成功后在锁外销毁旧地址空间。
测试dispatcher在替换成功后直接返回，不再访问旧TrapFrame；架构返回路径重新获取新绑定。
PID、父子关系、内核栈及其他进程资源保留。

## A侧独立验收

- 审查包SHA256：3bfdca487db31c2f0cddd43ad410a6be8ab7d41bdd3aad0c83d2530944431854。
- 压缩包内560个导出文件哈希核对通过。
- Ubuntu Host专项4/4通过；两个用户ELF静态检查通过。
- RV64/QEMU exec-probe通过：无效路径、缺失路径及损坏ELF失败后旧程序继续执行。
- 连续四次替换成功，验证PID、内核栈、argv、新BSS及重复替换页面回收。
- 替换后的时钟和睡眠路径正常，最终退出状态42。
- B候选仓库normal启动回归通过，退出状态7，无Exec probe输出。
- 原有11组回归通过：context、context-paging、h2-irq、h2-irq-paging、h2-irq-fault、h2-idle、h2-idle-paging、h2-user、h2-fork、h2-fork-fault、aspace。
- h2-irq-fault的内核非法指令PANIC为预期结果。
- 正式H2工作区应用补丁后，normal和exec-probe重新编译并运行通过。
- QEMU限时退出码124仅表示结束采集，验收依据为串口成功标记和预期异常检查。

## 证据与校验

- docs/evidence/H2_EXEC_INDEPENDENT/：9份A独立复核证据。
- 其manifest SHA256：318ccf944d915f6e7646c81de99d303d08b8524f07eda3643356e62b9b1dd58d。
- docs/evidence/H2_EXEC_INTEGRATION/：43份集成、回归、编译及补丁证据。
- 其manifest SHA256：08a684dcf8cd8668124f46896d3a5564fbd3648f8b11ce00473ce7b775b3b78b。
- A交接：docs/handoff/H2_EXEC_INTEGRATION.md；B原始交接文档同时保留。
- B早期文档中尚未QEMU验收的说明属于历史状态，本轮A原始串口证据记录了后续独立复测结果。
- 暂存73个文件，B来源内容及52份证据哈希核对通过，暂存格式检查通过。

## 边界及后续事项

专项测试路径适配器使用内嵌ELF，不调用C文件系统读取接口。
正式normal的SYS_EXEC仍返回-ENOSYS，不声称磁盘路径Exec已经完成。
磁盘ELF读取、文件引用管理及非空FD/cwd生命周期留待B/C联合验收。
本轮基于单核RV64、QEMU virt、128 MiB环境，不扩展为多核验收结论。
include/kernel/asm_offsets.h和tools/__pycache__/为未跟踪生成内容，未纳入提交。
本记录在功能提交推送成功后整理，作为独立H2X7文档提交。
