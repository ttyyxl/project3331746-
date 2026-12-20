# ABC 最终合并与主分支发布记录

## 1. 发布结果

仓库：https://github.com/ttyyxl/project3331746-
主分支：main
功能合并提交：82620ca2b4dd2c6f8dab02ce97955ce1bf66fe28
第一父提交：76c643174673c53c3eb30d3e07cde107393091df（已签收集成及补充文档）
第二父提交：6ae83a369811970640fade14b48fafa5afdaa098（此前 main）
合并提交日期：2026-12-19T21:37:08+08:00（Git记录；精确推送时间未单独记录）

用户实际执行普通非强制推送 HEAD:refs/heads/main，终端确认：

    6ae83a3..82620ca HEAD -> main

第三、四阶段统一成果正式进入 GitHub main，保留此前主分支和集成分支历史。本文为事后文档回执，不重复计作成员阶段功能上传次数。此后文档提交不改变上述功能发布SHA。

## 2. 固定提供方与签收

A 提供方01bb436c7055b61eebea79532c29932b9ab7a5df（功能计数提交663e14d）；B统一版本17ddf578dd2ff03064e4fd96e1ae6c6c1341d22d；C提供方89c56483d1db38b0357ae68229cceaaa51e1287e。实际集成覆盖和历史详见sources.json、各交接说明及Git合并图，不能将提供方SHA当作所有实验的trace身份。

B/C均明确同意b8f9ba9c56db63c7f9f03ea921a552c58781979d进入main合并流程。B关闭全局trace关闭启动故障保留项；C独立四份干净检出确认Shell/Workload乘P4_TRACE=0/1均通过，关闭INIT_ELF输出路径保留项。后续76c6431仅补C的14份材料和签收说明。
最终确认摘要见 docs/handoff/ABC_FINAL_SIGNOFF.md；用户转达的群内回复作为确认来源，不伪装为他人Git签名。

## 3. main历史协调和实际冲突处理

main与集成分支分叉，合并前检查main独有28个提交、集成独有64个提交。未强推覆盖main。在build/abc-main-merge-heq5_2j4/candidate隔离合并。
12个冲突文件逐项解决；旧FS/进程/启动接线采用已签收的新版本。自动合并的相关生产文件同时核对。相对76c6431，最终生产输入仅mm/elf.c有变化：保留旧main的空PT_LOAD修复，先检查文件边界，memsz为0时跳过，不因空段虚拟地址/权限拒绝。
旧BC2测试依赖已替代的接口和构建模式，9份源码原字节迁入docs/evidence/LEGACY_MAIN_BC2/，保留来源及哈希，不声称仍可作为新版活动回归，也不声称全部断言已有一一替代。
详情见 docs/handoff/ABC_MAIN_MERGE_RESOLUTION.md。旧main新增过程记录和历史证据保留。

## 4. 合并增量验证

成员A在Ubuntu虚拟机实际执行：
- test_elf_loader.py、test_exec_image_host.py、test_proc_exec_commit_host.py：Host回归通过。
- MODE=exec-probe：RV64构建及真实QEMU运行通过，覆盖Exec替换/失败回滚、分配耗尽及Fork-sbrk-Exec-Exit-Wait链路标记。
- 增加空PT_LOAD直接测试：合法空文件区间可忽略，文件偏移越界仍返回-ENOEXEC，测试通过。

证据：docs/evidence/ABC_MAIN_MERGE_ELF/。生产差异断言确认仅mm/elf.c；无未解决冲突；提交后工作区干净。合并提交同时包含76c6431与旧main祖先，推送前再次确认远端main未变。未因该增量重新运行完整恢复矩阵，不冒称新SHA运行982次。

## 5. 已有联合验收与限制

设备计数、trace开关、块锁竞争、故障停止服务、Sv39、真实Shell、生命周期及启动门控证据见各ABC交接/证据索引。
A独立审计b411原始归档：日志首次恢复262/262、恢复再次中断637/637、无日志61/83，22个结构失败保留为对照反例。逐例哈希、轨迹/前缀重放字节及982次A fsck重检与B报告一致；本地审计未重跑QEMU。归档trace仍标559d64e，源码比较和溯源限制详见docs/evidence/A_ABC_FINAL_AUDIT/及ABC_FINAL_REVIEW_STATUS.md，不将结论改写为最新SHA全矩阵重跑。
范围仅单hart、model-ordered-512、有序成功写前缀及二次恢复。无真实硬件FLUSH保证；失败/不确定写可能已修改磁盘，不混入成功写前缀证明。
全局P4_TRACE=0修复fw_cfg映射；启动首尾输出仍链接，不声称完全移除trace库或关闭串口。干净构建修复延迟展开INIT_ELF，未改FS/Journal/ABI或磁盘格式。

## 6. 材料索引与后续交付

- docs/handoff/ABC_FINAL_SIGNOFF.md：三方确认与范围。
- docs/handoff/ABC_C_DOCUMENT_PROVENANCE.json：从C固定版本原字节补齐9份阶段记录、5份交接/实验文档，共14份及SHA256。
- docs/handoff/ABC_CLEAN_BUILD_FIX.md、ABC_FINAL_REVIEW_STATUS.md、ABC_UNIFIED_COUNTER.md：最终修复及专项说明。
- docs/evidence/A_ABC_FINAL_AUDIT/：独立矩阵审计产物。
- docs/evidence/ABC_MAIN_MERGE_ELF/：合并增量测试。

本文不认证所有竞赛材料已经完整打包。比赛要求、设计文档、演示入口、许可和AI使用声明、外置原始归档可获取性、竞赛托管仓库同步及最终提交回执仍需按实际提交要求逐项核对。GitHub main发布成功不等于比赛提交完成。
AI协助实现、审查、脚本和文档整理；成员A实际执行虚拟机命令。此前过程记录保留当时状态，不改写历史。
