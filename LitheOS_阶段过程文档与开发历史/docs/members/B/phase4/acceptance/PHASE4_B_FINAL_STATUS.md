# 第四阶段 B 交付审计

2026-12-18。基线 a9d4193，代码及回执见 [第五次记录](../development/成员B第4阶段第5次上传过程记录.md)。本批重新逐段核对分工 V2 全 12 节、契约 V1 全 21 节、过程模板及说明。四份本地参考文件未纳入提交。上阶段仅核验本阶段依赖。分工第三、四、六节界定 D8–11，第一、二、五节用于范围及预算，七至九节用于接口和实验，十至十二节用于降级、来源与交付。COW 启动条件未满足。D12–15 的发布、跨人复现、tag 与现场演示未计为本阶段已完成。

**正式口径**：分工第四节 B 明列 8 项，契约 §1 归 B01–B04 四模块。8 项横跨全项目，按本阶段所用范围归类，COMPLETE 3（1、2、6），PARTIAL 5（3、4、5、7、8），MISSING 0，BLOCKED 0，NOT_VERIFIED 0。部分完成项含依赖，不能由此推断联合阻塞为零。下表另按可单独验收的工作拆为 16 行，COMPLETE 11，PARTIAL 0，MISSING 0，BLOCKED 5，NOT_VERIFIED 0。编号首位对应正式任务。状态互斥，两个口径不可相加。

|编号|正式任务|责任方|当前实现|验证证据|可独立|本轮处理|
|---|---|---|---|---|---|---|
|1a|PCB、栈、切换、RR|B|COMPLETE kernel/proc.c|guest/idle1、idle2|是|两次回归|
|2a|生命周期与同步|B|COMPLETE proc.c、exec.c、fd.c|rv.txt、final.txt|是|进程容量、sleep、孤儿回收|
|3a|syscall、用户库、V1 适配|B|COMPLETE syscall.c、user/syscall.c|final.txt、tests/b4_consumer.c|是|跨编译与注入|
|3b|真实 cwd、FD、文件及统计|B/C|BLOCKED 消费端已有|C02–05、13|否|明确偏移、上限和错误|
|4a|ELF、init、Shell 与命令|B|COMPLETE user/disk_boot.c、service.c、commands.c|files-fixed.txt、final.txt|是|新增磁盘 meminfo、fsstat 命令|
|4b|磁盘加载及交互|ABC|BLOCKED|A01、C01/06/08|否|核对启动顺序|
|5a|Pipe、dup、单管道与重定向|B|COMPLETE pipe.c、pipe_file.c、foreground.c|pipe.txt、guest、final.txt|是|资源与 Linux 前台任务复测|
|5b|真实端点文件联接|B/C|BLOCKED|C07|否|列出最终 put 条件|
|6a|ps、进程实验|B|COMPLETE proc_snapshot、user/init.c|guest、rv.txt|是|下方教学步骤|
|7a|配置、OP 生产、六负载|B|COMPLETE workload.c、crash_workload.c|files-fixed.txt、guest/create、mkdir、final.txt|是|核对参数与失败 OP|
|7b|采集与切点|B|COMPLETE core.py、capture.py、rebuild.py|audit.txt、a/probe|是|重建 13 张裸盘，校验版本来源|
|7c|事件、oracle、恢复及二次驱动|B|COMPLETE core.py、batch.py、suite.py|before.txt、final.txt、reject.txt|是|补日志顺序、父结果约束和异常退出分类|
|7d|V1 运行期接线与两模式采集|ABC|BLOCKED|A04–06、C11/14|否|待真实回调后 B 接线|
|7e|全切点重启、幂等|ABC|BLOCKED|C12、negative/second|否|复测三次拒绝，真实有效恢复 0|
|8a|机器结果及展示|B|COMPLETE report.py|report/、a/probe/metrics.json|是|分组 CSV、静态 HTML、每启动指标|
|8b|进程、用户态、实验章节与方法|B|COMPLETE 本文与联合验收单|本目录脚本、原始日志|是|固定复现入口和失败样例|

正式第 8 项跨人复现与完整联合数据尚缺。**独立范围内已达到本批交付标准**，当前未发现可脱离提供端继续实现的明确必达项。B 仍负责在接口到位后接入回调、完成统一内核运行验证、保留失败盘并解释实际数据。无完整 V1 恢复结论。详见 [A 清单](../handoff/PHASE4_A_DEPENDENCIES.md)、[C 清单](../handoff/PHASE4_C_DEPENDENCIES.md)、[联合清单](../../../../integration/reviews/PHASE4_ABC_JOINT_ACCEPTANCE.md)。

## 实现审查与教学实验

契约 §§2–5 固定单 hart、Sv39、U/S 边界和负 errno。§§6–8、13 中 EMBRYO 在资源齐备后才发布，用户 tick 累加，切入累计 context_switches。条件锁下 while 检查，proc_sleep 登记等待并释放条件锁，返回重取；IRQ 仅短锁唤醒。exit 摘除 FD 并在锁外 put，wait 写出状态后回收，禁止仍在当前栈上释放栈。用户 ecall 使用 a7 与 a0–a5；未知号 -ENOSYS。B 预验范围，最多 2048 字节分块，出错返回已有进度。dup/fork 增加同一 file 引用，独立表项不复制偏移。exec 新地址空间成功后才替换，首个用户态引导再 exec /bin/init。管道为 512 字节，最后写端关闭后先排空再 EOF，最后读端关闭后未写入返回 EPIPE，已写入返回进度。父 Shell 关闭两端再 wait，cd 留在父进程。

契约 §§9–12、14–16 的跨模块顺序见 A/C 表。B 在真实调用前后记录 OP，失败保留负返回，C 独立记录事务。固定场景校验预留、payload、descriptor、四处模型屏障、提交确认、安装块去重和内容集合、清零、复用。主机按实际字节重建，磁盘结构与 CRC 判读归 A。当前验证器面向固定小操作和约定事件序列，不能用于推断任意大写原子性。raw_block_writes 统计成功请求，写放大为 512×成功块写/成功文件写字节，零分母用 null。不同启动不相减。§§17–21 对应依赖、INT、构建和联合冻结，未改变公共 ABI。

**实验目标**：从两个以上计算任务、定时睡眠和 Pipe 观察调度、阻塞、最终回收。先了解用户 tick、等待队列与文件对象引用。版本以第五次代码提交为准，无新 tag。全新构建目录执行：

```bash
bash docs/phase4/final/rv.sh build/class45
bash docs/phase4/fourth/pipe.sh
python3 -B -m unittest discover -s tests -p test_foreground.py -v
```

在 guest/idle1、idle2 的 serial.txt 核对两次退出均 44、切入均 71、用户 tick 为 51 和 55、至少两次切入且有 tick 的任务均 7、空闲页均恢复到 28038。数值随调度变化，用 tools/crash/runtime.py 与终态约束判定，不把 tick 当真实硬件耗时。QMP quit 在 idle 恢复且无活进程后发送。可观察失败为 guest/create 和 mkdir 在无文件后端时返回 -38，进程状态 1，QEMU 退出 0。思考：为什么子进程退出后读者还可能一直等？父进程或另一个子进程仍持写端引用，只有最后一份释放才触发 EOF。为什么进程已退出仍占槽？wait 必须保留可读状态，写出失败不能丢失僵尸。

来源为仓库 B 基线与本次增量，提供端源码只在独立构建目录使用。Codex 辅助审查、实现、实测和整理。文档按分工采用 CC-BY-SA 4.0；团队统一来源和许可清单待发布时复核。
