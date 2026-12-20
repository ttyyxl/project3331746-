# 联合开发与签收

| 阶段 | 协作与交付 | 核对入口 |
|---|---|---|
| HB1 | A、B 的内核基础与 C 的磁盘格式和缓存接入 | [首次合并](development/HB1第一阶段ABC联合合并及上传过程记录.md) |
| H2 | A 提供运行环境，B 接入用户态与进程生命周期 | [阶段收尾](handoff/H2_CLOSEOUT.md) |
| BC2 | B 提出文件操作需求，C 交付路径和文件访问 | [集成审查](reviews/BC2_MAIN_INTEGRATION_REVIEW.md) |
| 文件与设备 | A 提供 UART、块上下文与成功写计数，C 提供文件对象和恢复，B 接入 Shell、Exec 与统计 | [C 交接](handoff/成员C第三阶段第3次至最终上传_ABC联合交接说明.md)、[设备验证](handoff/ABC_UNIFIED_COUNTER.md) |
| 联合验收 | B 采集切点和恢复结果，A 复核轨迹、镜像与 fsck，C 核对接口与构建 | [实验](experiments/README.md)、[签收](reviews/ABC_FINAL_SIGNOFF.md) |

## 版本与历史状态

- `0b567443` 是统一功能组合。b411 保留早期 trace 标签，具体来源见[审计结论](../evidence/ABC/A_ABC_FINAL_AUDIT/B411_INDEPENDENT_AUDIT/A独立审计结论.md)。
- `f67500a` 解开 fw_cfg 与 trace 的依赖，`b8f9ba9` 修正干净构建并完成签收。历史清单中的“待确认”按对应时点阅读。
- `82620ca` 合并双方历史并保留 ELF 修复，见[主分支发布记录](reviews/ABC最终合并与主分支发布记录.md)。本轮复现基于 `5922ba0`。比赛 GitLab 的实际交付提交需在目标仓库核对。
- 原有记录中的推送状态描述当时操作。归档提交、功能签收、比赛上交分别记录。目录迁移后的链接调整见[证据说明](../evidence/README.md)。
