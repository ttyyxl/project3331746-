# BC-03 提交前最终审查报告

## 审查范围与当前 Git 基线

- 工作分支：`dev-B-C-phase2-integration`
- 本轮工作树基线：`89d92a4 feat: add isolated B/C filesystem boot integration probe` 之后的未提交 BC-03 修改。
- 上游跟踪分支：以当前 Git worktree 的 `@{upstream}` 为准；本报告生成时同时保存最新 Git 状态快照。
- 不切换、不合并、不修改 `dev-B-phase3`。
- 本报告只认定 BC-03 的隔离集成范围，不宣称默认 `MODE=normal` 已接入 C 文件系统。

## 核心代码审查

### INIT cwd 与失败回滚

`proc_init_cwd()` 从 `fs_root()` 获取借用 root inode，并通过 `inode_get()` 为未发布 INIT 建立独立引用。`init_spawn_image()` 在 cwd/测试 FD 附加或 runnable 发布失败时调用 `proc_drop_c_resources()`；该 helper 先在 `table_lock` 下摘除并清空 EMBRYO 的资源字段，再在锁外执行 `file_put()` / `inode_put()`。

### Fork 继承与失败回滚

Fork 在单 hart、SIE 关闭的构造窗口中快照父进程 cwd/FD。实现先检查 inode/file 引用有效性、重复 FD 对同一 file 对象的引用增量和溢出边界，再获取引用。子进程继续共享同一 `struct file *`，保持共享 offset。资源获取后若 runnable 发布失败，先摘除子 PCB 资源字段，再锁外释放引用。

### Exit、Wait 与 Orphan Reaper

退出资源释放由调度器 continuation 在切换离开退出进程内核栈后执行。资源字段在 `table_lock` 下摘除，`file_put()` / `inode_put()` 在锁外执行。Wait 和 orphan 回收均以资源字段已清空为前提，避免 PCB 槽位复用时遗留文件系统引用。

### A/C 边界

BC-03 调用 C 已交付的 `fs_root()`、`inode_get/put()`、`file_get/put()`；没有修改 `kernel/fs.c` 或 `drivers/virtio_blk.c`。`mm/elf.c` 存在一项空 `PT_LOAD` 兼容性改动，属于 A 的 ELF 加载边界，已单独导出 `BC03_ELF_FIX_A_REVIEW.patch` 和审阅说明。**A 尚未确认前，该文件不得混入 BC-03 提交。**

## 验收证据

- Host：`BC03_VALIDATION_HOST_TESTS_FINALIZATION.log` 记录 48 项测试、11.308s、`OK`。其中测试内部打印的 `ENV_ERROR` JSON 是预期负例，测试本身结果为 `ok`。
- RV64/QEMU：`BC03_VALIDATION_RISCV_LIFECYCLE_FINAL.log` 包含真实磁盘文件附加 INIT FD、Fork cwd/FD 继承、子进程 Exit/Wait、父进程退出后的 orphan 引用保持及最终回收等全部 PASS 标记；记录中未发现 FAIL/PANIC。
- GCC：`BC03_VALIDATION_RISCV_LIFECYCLE_RV64_GCC_BUILD_FINAL.log` 记录 `riscv64-unknown-elf-gcc 10.2.0` 对 `MODE=bc-fs-lifecycle-rv64` 的成功构建，生成 INIT ELF 和 Kernel ELF。
- INIT 构造失败回滚的动态覆盖来自 Host helper 自测及配置测试；当前 QEMU workload 没有故意注入 `proc_publish_runnable()` 失败，因此不能声称该失败分支已在 QEMU 上端到端触发。
- `BC03_FILE_MANIFEST.sha256` 在本轮脚本执行后重新计算，覆盖最终文档、审查快照、测试日志、GCC 构建日志和源码文件；清单不对自身计算哈希。

## 范围边界

本次真实文件系统生命周期在 `bc-fs-lifecycle` 和 `bc-fs-lifecycle-rv64` 专用模式中验证。默认 `MODE=normal` 尚未定义 `B_C_FS` 或链接 `kernel/fs.c`，因此不属于本次交付结论。OPEN/READ/WRITE/CLOSE/DUP/PIPE/CHDIR/MKDIR/UNLINK 等系统调用和磁盘 EXEC 留待后续阶段。

## 提交策略与当前阻断项

1. 先将 `BC03_ELF_FIX_A_REVIEW.patch` 交 A 审阅。若 A 同意，建议将 ELF 修复作为独立提交；若 A 要求补测试或调整，先完成 A 的要求并重新运行 Host、GCC build、QEMU 验收。
2. ELF 修复确认并独立提交后，再将 BC-03 的 Makefile、B 生产代码、Host/RV64 测试、BC-03 文档和验收证据作为单独提交。不得把 `mm/elf.c` 混进 BC-03 提交。
3. 默认 normal 生产模式接入另立后续任务，不阻塞 BC-03 的隔离模式交付。
4. 当前工作区此前显示本地 `dev-B-C-phase2-integration` 跟踪 `origin/dev-B-exec-h2x6`。提交后禁止直接使用不带目标的 `git push`；先明确远端目标分支，再使用显式 refspec。
5. 本轮脚本不执行 `git add`、`git commit` 或 `git push`，也不切换分支；提交前仍须在 Ubuntu 实际 Git worktree 中完成 A 审阅和精确暂存。
