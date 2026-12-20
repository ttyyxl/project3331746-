# B/C 第二阶段文件系统启动集成（Step 1）

## 1. 基线与分支关系

- 本集成分支：`dev-B-C-phase2-integration`
- B 第二阶段 Exec 基线：`origin/dev-B-exec-h2x6`，提交 `258e26995cc3a98d3ec2f97d45dd3efa3e2b8ccb`
- 原 B/C 联调基线：`dev-B-C-phase2`，提交 `73f459bbde7fd18a81a208a81cefb04ffbca4efc`
- 两者 merge-base：`73f459bbde7fd18a81a208a81cefb04ffbca4efc`
- C 文件系统接口来源：`origin/dev-C-fs-api`，提交 `5fc7f62b9cfcda1ae8931172a596fdc42fb35f51`

`dev-B-exec-h2x6` 是 `dev-B-C-phase2` 的线性后代，包含 H2X4、H2X5、H2X6、P2-04 Exec 核心和对应验收材料。本集成以该后代为基线，避免丢失第二阶段 Exec 成果；没有合并或引用第三阶段代码。

## 2. 本步实际集成内容

从 C 分支选择性引入：

- `include/kernel/fs.h`
- `kernel/fs.c`
- `kernel/buf.c`（包含缓存满时驱逐槽位的修复）
- `tools/mkfs/mkfs.py`（包含超级块 CRC 计算和根目录 size=512 的修正）

保留 B 的：

- `kernel/main.c` 生产启动入口
- `drivers/virtio_blk.c`（包括 H2 paging/DMA 与 timer IRQ 兼容修改）
- B 的 Makefile 模式与 P2-04 ELF 嵌入构建
- 调度器、上下文切换、U-mode trap/return、Fork/Wait/Exit 和 Exec 核心

新增 `MODE=bc-fs-probe` 专项启动模式：

1. 编译并链接 C 的真实 `kernel/fs.c`。
2. 使用 B 的生产 `kernel/main.c`，不替换成 C 的独立测试 main。
3. `block_init()` 成功后调用 `binit()`、`fs_init()`。
4. 检查 `fs_root()` 非空且 `fs_isdir()` 为真。
5. QEMU 使用真实 `base.img` VirtIO 块设备启动。
6. 若 `base.img` 不存在，`make run` 会调用 C 的 mkfs 脚本创建 16 MiB 初始镜像；若文件已存在则不会自动重格式化。

本模式仍使用 B 当前已验收的 embedded INIT ELF。它只验收块设备挂载、buffer cache 和 root inode 读取，不宣称已完成磁盘文件读取或磁盘 EXEC。

## 3. 当前已知接口限制（尚未在本步修复）

以下问题仍需 C 在其独立分支修复或明确交接：

- `fs_init()` 当前返回 `void`，且当前实现未验证 superblock magic/CRC/布局；本步只能通过 `fs_root()` 和 `fs_isdir()` 做根 inode 最小检查。
- `bread()` 的底层 `block_read()` 失败路径仍可能死循环；`bwrite()` 未传播写失败且会清 dirty。不能将当前缓存错误路径视为生产级完成。
- `fs_unlink()` 检查打开的 `file`，但没有保护 cwd 等独立 inode 引用；目录空检查和回收也只覆盖 `direct[0]`。
- `fs_write()` 仍有 `offset + n` 整数溢出风险。
- 普通文件上限仍为 4 KiB，indirect 未实现。

因此，本步是可编译的启动集成探针，不是文件系统完整生产验收，也不应在这些限制修复前开放全部文件系统系统调用。

## 4. INIT ELF 大小检查

在当前生成环境使用 Clang 的 `riscv64-unknown-elf` target，按 Makefile 的用户 ELF 编译参数构建 `user/init.c`，得到文件大小 **11,384 bytes**。这超过 C 当前 4 KiB 文件上限，因此不能直接将当前 ELF 写入 C V1 文件系统并完成磁盘 EXEC。

该大小来自 Clang 交叉编译验证；团队 Ubuntu 上的 `riscv64-unknown-elf-gcc` 应再执行一次 `stat` 确认 GCC 实际产物大小。无论具体大小是否略有差异，磁盘 EXEC 的前置条件是 C 提供 >4 KiB 文件支持，或 B/C 共同确认另一种兼容 ELF 产物方案。当前不擅自修改 ELF ABI/链接布局来绕过文件系统上限。

## 5. 本地构建验证

生成环境没有 `riscv64-unknown-elf-gcc` 和 QEMU。使用 Clang RV64 target 兼容包装器完成：

- `MODE=bc-fs-probe` RV64 kernel + INIT ELF 构建成功。
- 链接产物包含 `fs_init` / `fs_root`。
- C mkfs 生成 16 MiB 镜像；超级块字段和 CRC、root inode type、root directory `.` / `..` 均通过离线检查。
- `python3 -B -m unittest discover -s tests -p 'test_*.py' -v`：38 tests，全部通过。

本生成环境没有 QEMU，未运行真实 RV64/QEMU 启动。团队 Ubuntu 的 QEMU 串口日志才是本步运行验收证据。

## 6. 团队 Ubuntu 验收命令

在新建的第二阶段集成 worktree 根目录运行：

```bash
make -B MODE=bc-fs-probe
make MODE=bc-fs-probe run
```

预期新增串口标记：

```text
HB1: block and buffer cache ready
B/C FS: root inode loaded from disk PASS
```

随后应继续出现 B 已有的 INIT 启动和调度输出。若 block 初始化或 root inode 检查失败，内核应 panic，而不是继续假装文件系统已就绪。

请保留完整 build log、QEMU 命令和原始串口日志，不覆盖历史 H2/P2-04 证据。
