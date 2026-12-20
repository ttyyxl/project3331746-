# HB1 第一阶段 ABC 联合合并及上传过程记录

2026 年 12 月 13 日（北京时间）｜LitheOS · 从零造内核队

## 1. 上传结果

GitLab 已接受首次推送并创建 `HB1`。本地同名分支已设置为跟踪 `gitlab/HB1`。本次交付目标为独立分支，未发起合并请求。记录依据 Ubuntu 虚拟机的集成、提交及推送输出整理。

- 目标仓库：`https://gitlab.eduxiji.net/T2026102559913584/project3331746-427683.git`
- 本地集成提交：`f575cff601fd09fe30fd46c1c4b0b80b38a0be61`
- 直接父提交：`0a999b8c4c01b0006e57cd083f4ec9d6f414514b`（H1）
- 提交说明：`HB1: integrate H1 A/B with C phase-one snapshot 1da2272 and required virtio support`
- 相对 H1：11 个文件，新增 910 行、删除 2 行。

## 2. 版本选择与集成方式

| 来源 | 引用 | 本次使用方式 |
|---|---|---|
| A 第一阶段 | `origin/A1` · `9773850` | 经 H1 继承 |
| B 第一阶段 | `origin/dev-B` · `b434779` | 经 H1 继承 |
| A/B 联合基线 | `origin/H1` · `0a999b8` | 创建 HB1 的起点 |
| C 第一阶段已上传部分 | `origin/dev-C-phase1` · `1da2272` | 提取相对 `0abefff` 的增量，适配启动与构建 |

C 的开发基线为 A3。直接合并该分支会引入后续阶段历史，因此在 H1 上形成单父提交。C 的代码以文件增量形式纳入，C 分支尖端不是 HB1 的第二父提交。另从 C 快照提取所依赖的 VirtIO 驱动及头文件。

## 3. 文件与启动适配

| 文件 | 作用 |
|---|---|
| `Makefile`、`kernel/main.c` | 链接块设备和缓存模块；在 `page_init()` 后调用 `block_init()`，成功后执行 `binit()` |
| `drivers/virtio_blk.c`、`drivers/virtio_internal.h`、`include/kernel/block.h` | 提供块设备读写接口及实现 |
| `include/kernel/buf.h`、`kernel/buf.c` | 接入 C 的基础缓冲区缓存 |
| `include/shared/fs_disk.h`、`tools/mkfs/mkfs.py` | 磁盘结构定义及镜像生成工具 |
| `docs/handoff/C_DISK_LAYOUT.md`、`docs/devlog/成员C第1阶段第1次上传过程记录.md` | 磁盘布局说明及 C 的阶段记录 |

## 4. 验证与范围

Ubuntu 虚拟机中执行 `hb1.py`，以 `make -B MODE=normal` 编译 RV64 内核，使用 mkfs 在临时目录生成 16 MiB 镜像。QEMU virt 以单 hart、128 MiB 内存挂载该镜像启动。脚本要求同时出现以下标记且未发现 panic，随后才创建提交：

```text
HB1: block and buffer cache ready
Early platform interfaces: OK
```

验证范围为编译、镜像生成、块设备及缓存初始化和早期启动。未据此认定缓存替换、实际文件读写、A/B 全量回归或崩溃恢复通过。此前 A4 的 300 项独立 fsck 回归不计入 HB1。提交后出现的未跟踪 `tools/__pycache__/` 未包含在本次新增文件中。

## 5. GitLab 推送与复核

原 GitHub 远程名为 `origin`，竞赛 GitLab 远程名为 `gitlab`。推送前 `git ls-remote gitlab` 返回 0，未列出引用。实际执行：

```bash
git -c http.proxy= push -u gitlab HB1
```

服务器回执：

```text
* [new branch]      HB1 -> HB1
Branch 'HB1' set up to track remote branch 'HB1' from 'gitlab'.
```

推送成功已确认。回执未列出远程完整哈希和默认分支。复核命令如下：

```bash
git rev-parse HB1
git rev-parse gitlab/HB1
git -c http.proxy= ls-remote --symref gitlab HEAD refs/heads/HB1
```

核对 `refs/heads/HB1` 与本地集成提交。若返回 `ref: refs/heads/HB1 HEAD`，说明查询时默认分支为 HB1。本记录在推送后生成，不包含在上述功能提交中。
