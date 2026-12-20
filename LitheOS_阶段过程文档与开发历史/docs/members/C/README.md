# 成员 C · 文件系统开发与验收

共 19 篇个人过程记录。下表按原始编号归档，每篇可以包含多次提交或推送。历史说明保留当时的接口、测试结果和待办项。当前接口见[公共契约入口](../../contracts/README.md)，联合结论见[最终签收](../../integration/reviews/ABC_FINAL_SIGNOFF.md)和[主分支合并说明](../../integration/reviews/ABC_MAIN_MERGE_RESOLUTION.md)。

## 第一阶段 · 磁盘格式与块缓存

[第 1 次记录](phase1/development/成员C第1阶段第1次上传过程记录.md)的第 6 节将多笔改动合写在最后一笔提交下。按 `dev-C-phase1` 历史分列如下。

| 提交 | 实际内容 |
|---|---|
| `89b0ff9` | 磁盘头文件、mkfs 工具和[布局说明](phase1/handoff/C_DISK_LAYOUT.md) |
| `8f315b4` | 缓存头文件及实现 |
| `5082822` | 在 Makefile 和内核启动入口接入驱动与缓存 |
| `1da2272` | 个人过程记录，也是 [HB1 联合集成](../../integration/development/HB1第一阶段ABC联合合并及上传过程记录.md)采用的 C 快照 |

原回执的范围为 `89b0ff9..5082822`，起点已在远端。仅凭这些提交无法确定全部推送次数。

## 第二阶段 · 文件系统接口与联调

[给 A 的六条审查答复](phase2/handoff/review_reply_A.md)来自 `dev-C-phase2@972a148`。[给 B 的接口说明](phase2/handoff/C_FS_API_SYNC.md)取自 `dev-C-fs-api@24b3aaa`，其中保留了旧版接口与当时的构建条件。两份原件在来源提交中均位于 `docs/handoff/`。

| 过程记录 | 该批次代表提交 | 记录提交 |
|---|---|---|
| [第 1 次](phase2/development/成员C第2阶段第1次上传过程记录.md) | `6e29996` | `f461a09` |
| [第 2 次](phase2/development/成员C第2阶段第2次上传过程记录.md) | `34cfce9` | `8f6796b` |
| [第 3 次](phase2/development/成员C第2阶段第3次上传过程记录.md) | `ada3ef6` | `55abe88` |
| [第 4 次](phase2/development/成员C第2阶段第4次上传过程记录.md) | `3ef67d3` | `972a148` |
| [第 5 次](phase2/development/成员C第2阶段第5次上传过程记录.md) | `7de9203` | `972a148` |
| [第 6 次](phase2/development/成员C第2阶段第6次上传过程记录.md) | `d097c0e` | `2b68e0c` |
| [第 7 次](phase2/development/成员C第2阶段第7次上传过程记录.md) | `84d934c/fcc41a8` | `24b3aaa` |
| [第 8 次](phase2/development/成员C第2阶段第8次上传过程记录.md) | `34c5527/c4260bd` | `24b3aaa` |
| [第 9 次](phase2/development/成员C第2阶段第9次上传过程记录.md) | `042e0e3/27766c6` | `24b3aaa` |

第 3 次记录在 `e4972f8` 更正了推送回执，归档采用更正稿。第 7～9 次原文由同一笔提交补记。代表提交中的两个版本分别对应 `dev-C-fs-api` 和 `dev-C-fs-on-bc2`，以斜线分隔。第 4 次历史验收日志可在原仓库用 `git show 3ef67d3:docs/evidence/C_stage2_upload4/fsapi-acceptance.log` 查看。

## 第三阶段 · 文件对象、日志与恢复

第 1 次在 `dev-C-bc2-fs-fix` 修复路径及写失败处理，第 2 次在 `dev-C-p3-console` 接入 Console。两次记录第 4 节分别列出故障注入和串口验证，干净镜像回归均记录为 98/98。第 2 次的原始日志保存在当时的 VM 路径 `~/logs/C_stage3_upload2_console/`，本索引未重新核验该目录。

| 过程记录 | 该批次代表提交 | 记录提交 |
|---|---|---|
| [第 1 次](phase3/development/成员C第3阶段第1次上传过程记录.md) | `240fa96` | `674e848` |
| [第 2 次](phase3/development/成员C第3阶段第2次上传过程记录.md) | `2625d85` | `fca4de1` |
| [第 3 次](phase3/development/成员C第3阶段第3次上传过程记录.md) | `9721e0b` | `60208cf` |
| [第 4 次](phase3/development/成员C第3阶段第4次上传过程记录.md) | `a96375a` | `aaef530` |
| [第 5 次](phase3/development/成员C第3阶段第5次上传过程记录.md) | `b77d465` | `f8ef2bd` |
| [第 6 次](phase3/development/成员C第3阶段第6次上传过程记录.md) | `c219e56` | `89cecb0` |
| [第 7 次](phase3/development/成员C第3阶段第7次上传过程记录.md) | `5c4476a` | `4d92244` |
| [第 8 次](phase3/development/成员C第3阶段第8次上传过程记录.md) | `c9ba7f8` | `eea0400` |
| [第 9 次](phase3/development/成员C第3阶段第9次上传过程记录.md) | `5b1017c` | `89c5648` |

第 3～9 次的代码和记录提交均可从 `dev-C-p3-console@89c5648` 追溯。原文中的“待推送”反映写作时点，表中记录的是 Git 历史，不能据此推断 GitLab 的提交时间。

- 接口交接见 [Console](phase3/handoff/C_P3_CONSOLE_FILE_CONTRACT.md)、[文件对象](phase3/handoff/C_P3_FILES.md)、[Journal](phase3/handoff/C_P3_JOURNAL.md) 和[累计交接说明](../../integration/handoff/成员C第三阶段第3次至最终上传_ABC联合交接说明.md)。
- 复现[存储实验](phase3/C_STORAGE_EXPERIMENT.md)时，按对应批次检出历史源码。历史脚本 `tools/verify_c_files.py` 和 `tools/verify_c_journal.py` 可在 `89c5648` 查阅。旧清单中的 `docs/devlog/` 对应本页各阶段的 `development/`。
- [联合验收索引](../../integration/reviews/ABC_FINAL_ACCEPTANCE_INDEX.md)与 [ABC 证据](../../evidence/ABC/)单独归档。单 hart、model-ordered-512 下，日志首次恢复 262/262、二次恢复 637/637，无日志对照 61/83，另有 22 个结构失败反例。独立审计复核了既有实验，未在最终 main 重跑整套 QEMU 矩阵。

### 迁移后的哈希核对

[原始归档清单](../../integration/handoff/ABC_C_DOCUMENT_PROVENANCE.json)保留历史路径和 SHA256。第三阶段第 7 次记录和存储实验报告各修正了一个相对链接，当前文件哈希随之变化。核对原件时，在含历史分支的仓库中执行以下命令，分别与清单中同名条目比对。

```bash
git show 89c5648:docs/devlog/成员C第3阶段第7次上传过程记录.md | sha256sum
git show 89c5648:docs/experiments/C_STORAGE_EXPERIMENT.md | sha256sum
```
