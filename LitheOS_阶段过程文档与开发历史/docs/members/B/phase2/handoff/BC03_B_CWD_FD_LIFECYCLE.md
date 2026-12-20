# BC-03：B 侧 cwd / FD 生命周期集成

## 基线与范围

- 工作分支：`dev-B-C-phase2-integration`
- 本次基线：Step 1 文件系统启动探针已应用后的工作树（用户侧 Git 提交为 `89d92a4`）
- 范围：严格限定 LitheOS 第二阶段；不读取、不合并、不修改 `dev-B-phase3`
- C 文件系统 API：沿用 `include/kernel/fs.h` 中已交付的 `fs_root`、`inode_get/put`、`file_get/put`
- A 的 `drivers/virtio_blk.c`：不修改

## 本次实现

1. **初始 cwd**：新增 B 内部 helper `proc_init_cwd()`。它从 `fs_root()` 获取借用根 inode，检查有效性和引用计数边界，再通过 `inode_get()` 为尚未发布的 INIT 进程建立独立拥有引用。INIT 发布失败时回滚该引用。
2. **Fork 继承**：在 `B_C_FS` 构建中取消“父进程存在 cwd/FD 就返回 `-ENOTSUP`”的旧限制。Fork 在单 hart、SIE 关闭的构造窗口中快照父进程引用；预先检查 inode/file 引用有效性、共享 file 对象的重复 FD 数量和溢出边界，再逐项 `inode_get()` / `file_get()`。子进程保留与父进程相同的 `struct file *`，因此共享 file offset。
3. **Fork 回滚**：引用复制只在所有检查通过后开始；若后续 runnable 发布失败，先在 `table_lock` 下清空子 PCB 的资源字段，再在锁外执行 `file_put()` / `inode_put()`，之后才释放地址空间和 EMBRYO 槽位。
4. **Exit 延迟释放**：仅由调度器 continuation 在切换离开退出进程内核栈后处理。先在 `table_lock` 下摘除并清空 cwd/FD 字段，随后锁外逐个 `file_put()`、最后 `inode_put()`。这避免最后一次 inode put 可能触发的磁盘 I/O 发生在进程表自旋锁内。
5. **Wait / Orphan Reaper**：继续复用现有 `stacks[i].busy` 退出回收预约。资源释放完成前保持 busy；资源字段清空、栈和地址空间回收后才允许 Wait 最终释放 PCB，孤儿子进程也只在自己的资源完成释放后自动回收。
6. **INIT 构造失败回滚**：`init_spawn_image()` 在 cwd 初始化、BC-03 测试钩子附加 FD 或 runnable 发布任一步失败时，统一调用 `proc_drop_c_resources()`。该 helper 只接受尚未发布的 EMBRYO，先在 `table_lock` 下摘除并清空全部 FD/cwd 字段，再在锁外逐个 `file_put()`、最后 `inode_put()`；因此重复 FD 指向同一 `struct file` 时也会逐项归还引用，不会把资源带入 PCB 槽位复用。
7. **隔离构建模式**：新增 `MODE=bc-fs-lifecycle`，使用真实 `kernel/fs.c`、Buffer Cache、VirtIO 驱动和 `base.img`，不改变既有 H2 测试模式。新增 `MODE=bc-fs-lifecycle-rv64` 专门执行真实文件系统的 RV64 生命周期验收；`bc-fs-probe` 保持原有探针回归。

## 自动化验证

- 新增 `tests/proc_fs_lifecycle_host_selftest.c`：验证 INIT root cwd 引用、INIT 构造失败时重复 FD/cwd 的完整回滚、Fork cwd/FD 继承、重复 FD 对同一 file 对象的引用计数、共享 file offset、地址空间克隆失败不泄漏、FD 引用溢出拒绝、子进程退出、父子先后退出及孤儿自动回收。
- 新增 Host FS 引用计数替身；所有 `inode_get/put`、`file_get/put` 均断言调用时没有持有 spinlock。该替身只用于 Host 测试，绝不进入目标内核。
- 新增 `tests/test_proc_fs_lifecycle_host.py` 与 `tests/test_bc_fs_lifecycle_config.py`。

## Ubuntu 验收命令与最终证据

目标环境由用户确认：

- Ubuntu 22.04.5
- QEMU 6.2.0
- `riscv64-unknown-elf-gcc` 10.2.0

复现命令：

```bash
cd /mnt/hgfs/vmwareshare/LitheOS-B-C-phase2-integration
python3 -B -m unittest discover -s tests -p 'test_*.py' -v
make -B MODE=bc-fs-lifecycle-rv64
make MODE=bc-fs-lifecycle-rv64 run
```

若 `base.img` 已存在，运行目标会直接使用现有镜像；只有镜像缺失时才调用 `tools/mkfs/mkfs.py` 创建，不要为了测试覆盖已有证据镜像。

### 最终 Host 证据

`BC03_VALIDATION_HOST_TESTS_FINALIZATION.log` 记录：

- `Ran 48 tests in 11.308s`
- `OK`

其中 `test_target_batch_stops_after_first_failure` 会在测试内部打印一个预期的 `ENV_ERROR` 负例 JSON；该测试本身结果为 `ok`，不代表整套测试失败。

### 最终 RV64/QEMU 证据

`BC03_VALIDATION_RISCV_LIFECYCLE_FINAL.log` 记录最终运行的串口标记：

```text
B/C FS: root inode loaded from disk PASS
B/C FS: init cwd reference attached PASS
BC03-RV64: real disk file attached to INIT FD PASS
BC03-RV64: fork #1 inherited real cwd+FD PASS
BC03-RV64: child exit released only child refs PASS
BC03-RV64: wait observed status and reclaimed child PCB PASS
BC03-RV64: fork #2 inherited real cwd+FD PASS
BC03-RV64: parent exit left orphan refs valid PASS
BC03-RV64: orphan exit released final refs and PCB PASS
BC03-RV64: ALL REAL FILESYSTEM LIFECYCLE CASES PASS
```

日志中未发现 `FAIL`、`PANIC` 或 `panic` 标记。日志末尾包含 QEMU monitor 的交互退出控制字符，不影响此前完整的验收标记。

### 证据边界与归档说明

1. **INIT 失败回滚的验证边界**：Host 生命周期自测直接调用 `proc_drop_c_resources()`，验证重复 FD 与 cwd 引用全部归还；配置测试验证 `init_spawn_image()` 在发布失败路径先调用该 helper、再解绑地址空间。当前 RV64/QEMU 用例验证真实文件系统下 INIT 成功构造、Fork、Exit、Wait 与 Orphan Reaper；它没有故意注入 `proc_publish_runnable()` 失败，因此不能表述为已在 QEMU 上端到端触发 INIT 失败回滚。
2. **最终 GCC 构建证据**：`BC03_VALIDATION_RISCV_LIFECYCLE_RV64_GCC_BUILD_FINAL.log` 记录了 Ubuntu 22.04.5 环境下使用 `riscv64-unknown-elf-gcc 10.2.0` 执行 `make -B MODE=bc-fs-lifecycle-rv64` 的完整输出，INIT ELF 与 Kernel ELF 均成功生成。此前的 `BC03_VALIDATION_RISCV_LIFECYCLE_BUILD.log` 是 Clang 17 对 `MODE=bc-fs-lifecycle` 的历史构建记录，予以保留，但不作为最终 GCC 构建证据。最终 QEMU 运行日志独立记录实际启动和生命周期验收结果。
3. **默认构建范围**：当前 Makefile 的默认 `MODE=normal` 尚未定义 `B_C_FS`，也未把 `kernel/fs.c` 纳入默认 normal 源文件。真实文件系统生命周期已在专用 `bc-fs-lifecycle` 与 `bc-fs-lifecycle-rv64` 模式中验证。因此本交付应准确称为“BC-03 隔离模式下的 B/C 文件系统进程资源生命周期集成”，不能宣称 C 文件系统已经进入默认 normal 生产构建。若项目验收要求默认 normal 启动也挂载文件系统，需要另行明确并完成生产模式切换及回归。
4. `BC03_FILE_MANIFEST.sha256` 覆盖最终 Host 测试日志、RV64/QEMU 日志、GCC 构建日志、Git 审查快照及相关源码和文档；清单不对自身计算哈希。

磁盘镜像快照保存在共享目录 `/mnt/hgfs/vmwareshare/BC03-evidence/images/`，本审查 ZIP 按要求未包含 16 MB 的 `base.img` 及快照副本。应以 Ubuntu 共享目录中的原始快照和 SHA256 记录为准。

## 未包含的工作

本包不实现 OPEN/READ/WRITE/CLOSE/DUP/PIPE/CHDIR/MKDIR/UNLINK 系统调用，也不实现磁盘 EXEC。它只完成 BC-03 进程 cwd/FD 引用生命周期，为 BC-04 系统调用接入提供基础。
