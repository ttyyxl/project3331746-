# A3阶段结束说明

## 一、阶段范围

成员A负责的A3阶段完成内核中断处理、用户Trap分发、
块写轨迹、A/B协作调度隔离联调及主机轨迹标识接入。

本次最终回归基线：0abefff7218abc21f5447fc3ee350a9568712376。
该基线与本次未提交改动共同参与测试，实际工作区源码哈希见归档manifest。

## 二、阶段交付内容

1. 内核定时器中断返回及致命异常处理。
2. 用户ecall、定时器及同步异常分发接口。
3. VirtIO块写成功、写错误、模型屏障及结束事件。
4. 512字节写入快照、Base64编码及CRC32校验。
5. 主机轨迹合法性校验和损坏输入拒绝。
6. 真实A上下文切换与固定版本B协作调度隔离测试。
7. QEMU fw_cfg主机轨迹标识接入及分页映射。
8. 自动化回归、独立证据归档和接口交接。

## 三、最终回归结果

| 测试组 | 数量 | 结果 |
|---|---:|---|
| arch | 18 | PASS |
| kernel-irq | 4 | PASS |
| proc-user | 4 | PASS |
| ab-coop | 2 | PASS |
| block | 12 | PASS |
| trace-host | 20 | PASS |
| trace-validator | 4 | PASS |
| 合计 | 64 | PASS |

64为测试条目合计，部分测试覆盖范围重叠。
arch组原始工具仅生成results.json，归档依据原始记录核验。

## 四、复现命令

```bash
python3 -B tools/check_arch.py
python3 -B tools/check_kernel_irq.py
python3 -B tools/check_proc_user.py
python3 -B tools/check_ab_coop.py
python3 -B tools/check_block.py
python3 -B tools/check_trace_host.py
python3 -B -m unittest discover -s tests -p test_write_trace.py -v
运行环境需要RV64交叉编译器、QEMU及对应Git历史对象。
五、联合验收边界
用户Trap路由测试使用B固定版本3642dc6。
协作调度测试使用B固定版本555cd59。
两组结果分别证明接口路由和协作调度测试范围内的行为。
不据此宣称默认内核已完成全部进程调度、退出或用户抢占。

另有A基线0abefff与B版本5274201的第二阶段独立联合验收，
其真实地址空间回收、硬件定时睡眠及用户退出测试材料单独交付B，
不计入本次64项回归，不覆盖B原有验收证据。
六、轨迹能力边界
当前固定QEMU virt平台、单hart、启动期同步块设备路径。
fw_cfg仅接入run_id和boot_id。
原始测试盘disk_version为0，事务上下文为NONE和0。
model-ordered-512模型屏障不等价于真实设备持久化承诺。
暂不宣称完整事务、崩溃恢复或并发文件系统轨迹已验收。
七、后续协作事项
- A：依据正式磁盘格式开展独立文件系统检查工具及后续集成。
- B：推进进程与系统调用集成、轨迹采集和切点镜像重建。
- C：提供磁盘格式、mkfs、文件系统实现及事务语义。
- 全员：依据冻结接口开展后续系统级联合验收。
上述事项不纳入本次A3阶段收尾范围。
八、证据索引
- docs/evidence/A3_CLOSE/summary.json
- docs/evidence/A3_CLOSE/manifest.json
- docs/evidence/A3_CLOSE/arch/
- docs/evidence/A3_CLOSE/kernel-irq/
- docs/evidence/A3_CLOSE/proc-user/
- docs/evidence/A3_CLOSE/ab-coop/
- docs/evidence/A3_CLOSE/block/
- docs/evidence/A3_CLOSE/trace-host/
- docs/evidence/A3_CLOSE/trace-validator/
历史验收证据保留。归档不包含磁盘镜像、ELF或B源码快照。
九、阶段结论
A3既定范围内的开发与最终回归已完成，7组64项测试全部通过。
本阶段交付以对应功能提交及其归档证据为准。
