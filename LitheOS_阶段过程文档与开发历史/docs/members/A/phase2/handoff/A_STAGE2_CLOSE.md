# A 第2阶段收尾：架构、内存与设备基础能力

## 验收范围

本阶段完成 A 分支上的架构、内存与设备基础能力及独立测试入口。
阶段编号是成员 A 的开发里程碑，不代表团队 v0.2 或完整内核已完成。

## 本轮实现

- 增加可返回的 S 模式内核陷阱入口，保存和恢复整数寄存器、sepc、sstatus。
- 裸地址和 Sv39 模式验证三次定时器中断后继续执行。
- 汇编探针检查29个通用寄存器及SP；t0用作探针临时寄存器，未专项检查。
- 增加固定 QEMU virt、hart 0 supervisor context 1 的 PLIC 配置、claim和complete。
- 增加PLIC页的内核分页映射与权限检查。
- 分页块读写模式使用真实Virtio完成中断，验证读12次、写及读回24次完成通知。
- 同步请求仍忙等通知，等待过程有超时；没有实现进程睡眠唤醒。

## 回归结果

- tools/check_arch.py：18项全部通过。
- tools/check_block.py：10项及宿主机完整镜像核对全部通过。
- tools/check_kernel_irq.py：4项全部通过。
- tools/check_ab_return.py：bind、return两项全部通过。

共34个用例条目，存在重复覆盖，不代表34项独立功能。
PLIC配置和空闲claim另有手工测试通过。
原始日志及JSON归档于 docs/evidence/A_stage2_close/，未归档磁盘镜像。

## 复现命令

python3 tools/check_arch.py
python3 tools/check_block.py
python3 tools/check_kernel_irq.py
python3 tools/check_ab_return.py

## 支持边界

- 单核、固定QEMU virt平台；PLIC上下文、MMIO位置及10MHz时基尚未由运行时DTB解析。
- 可返回入口按构建模式启用，普通模式仍保留致命异常入口；中断分发仍按测试模式分别链接。
- 不支持嵌套中断、SMP、并发块请求、调度或sleep/wakeup接入。
- A/B测试使用固定版本隔离源码，未表示最新dev-B已经合并或完成生产集成。
- 超时和错误ID属于软件观察注入；真实设备卡死及其他异常完成情况未全部覆盖。
- MODEL_FENCE属于model-ordered-512模型，不是真实硬件flush或任意掉电保证。
- 独立fsck、结构化块写轨迹、恢复实验及后续跨成员集成继续在后续阶段推进。
- 本次完成不代表exec、完整进程生命周期、文件系统或整个团队项目完成。

## 证据说明

结果依据本次实际运行日志。manifest中的提交号是运行时基线，源码哈希用于记录未提交修改；不能直接当作最终提交号。
部分旧脚本的scope描述未覆盖后来扩展，实际范围以用例、源码及本文为准。
