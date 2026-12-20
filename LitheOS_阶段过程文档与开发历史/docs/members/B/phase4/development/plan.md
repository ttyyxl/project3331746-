# v0.4 实施矩阵（按分工 D8–11）
> 最新复核见 [第五批状态和交接](../acceptance/PHASE4_B_FINAL_STATUS.md)。前次记录见 [第四批矩阵](../acceptance/fourth_matrix.md)。
> 第三批起点与验收见 [第三批矩阵](../acceptance/third_matrix.md)。

|编号|任务|责任方|依赖|当前状态|本轮计划|
|---|---|---|---|---|---|
|P0-1|块写、检查器与坏盘、锁和 pin 审查|A|块设备|PARTIAL|只读核对 A4|
|P0-2|事务、提交清除复用、回滚、删除与容量边界、启动重放|C|屏障|PARTIAL|核对 0703ffb journal|
|P0-3|采集、校验、全前缀重建|B|1|MISSING|先做独立副本与哈希|
|P0-4|批量重启、语义与结构检查、日志对照|B|3、恢复启动|MISSING|逐例计数并保存失败|
|P1-5|多负载、二次崩溃、报告|B|4|MISSING|从原切点重建|
|P1-6|调度与 IPC 实验|B|既有进程、Pipe、Shell|PARTIAL|并行复核进展、回收与错误|
|P0-7|无日志反例、日志恢复、统一回归、v0.4|ABC 联合|1–6|BLOCKED|等待统一内核|
|P2-8|成本统计|B|5|NOT_VERIFIED|区分写数与耗时|
