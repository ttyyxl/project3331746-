# BC-03 最终审查与复测报告

## 2026-12-17 最终复测更新

### 固定提交与审查结论

- 最终固定复测提交：`7ac149862dad7eddce493ce54be95a894faf770c`。
- 分支：`dev-B-C-phase2-integration`。
- ELF 最小修复代码提交：`8d57504 fix: handle empty ELF PT_LOAD segments`。
- 文档更新提交：`7ac1498 docs: add BC03 and ELF review reports`。
- A 已在固定提交上完成独立复测，确认 Host、六组 ELF、`INIT_VERIFY`、BC03 RV64 真实文件系统生命周期及 `MODE=normal` 启动通过，并认可空 `PT_LOAD` 最小修复。
- 本报告此前关于“A 尚未确认”“不得混入 BC-03 提交”的表述已过时。`mm/elf.c` 修复已经作为独立提交提交并推送；它没有与 BC-03 生产文件系统改动混成同一代码提交。

### 构建环境与关键参数

环境：Ubuntu 22.04.5、`riscv64-unknown-elf-gcc 10.2.0`、QEMU 6.2.0、OpenSBI v0.9，目标 RV64IMA / LP64。

BC03 RV64 测试构建及运行：

```bash
make clean MODE=bc-fs-lifecycle-rv64
make MODE=bc-fs-lifecycle-rv64 INIT_VERIFY=1
rm -f base.img
python3 tools/mkfs/mkfs.py
make MODE=bc-fs-lifecycle-rv64 INIT_VERIFY=1 run
```

关键编译参数：

```text
-march=rv64ima -mabi=lp64 -mcmodel=medany -msmall-data-limit=0
-ffreestanding -fno-builtin -fno-stack-protector -fno-pie
-std=c11 -Wall -Wextra -Werror -O2 -g -Iinclude
-DH2_KERNEL_IRQ -DH2_BOOT -ffunction-sections -fdata-sections
-Wl,--gc-sections -DB_C_FS -DBC03_RV64_TEST
-DH2_INIT_PROBE -Wl,--wrap=page_alloc
```

内核链接参数：`-nostdlib -nostartfiles -static -no-pie -Wl,--build-id=none -Wl,-T,arch/riscv/kernel.ld`。

另行构建不带 BC03 测试探针的专用生命周期模式：

```bash
make MODE=bc-fs-lifecycle BUILD=build/bc-fs-lifecycle-production
make MODE=bc-fs-lifecycle BUILD=build/bc-fs-lifecycle-production run
```

该命令构建生产 `user/init.c` 和内核，不链接 `tests/bc03_rv64.c` / `tests/init_loader.c`。A 另确认 `MODE=normal` 启动通过；二者是不同配置，不混为一谈。

### 验收证据索引

| 项目 | 证据来源 | 说明 |
|---|---|---|
| A 独立复测 | A 对固定提交 `7ac149862dad7eddce493ce54be95a894faf770c` 的书面反馈 | Host、六组 ELF、INIT_VERIFY、BC03 RV64 真实文件系统生命周期、normal 启动均通过；空 PT_LOAD 最小修复获认可。A 未在该反馈中提供逐项原始日志文件名。 |
| Host | `BC03_VALIDATION_HOST_TESTS_FINALIZATION.log` | 48 tests，11.308s，`OK`，为 B 保存的 Host 日志。 |
| RV64/QEMU 生命周期 | `BC03_VALIDATION_RISCV_LIFECYCLE_FINAL.log` | 真实磁盘文件附加 INIT FD、Fork cwd/FD 继承、子进程 Exit/Wait、父进程退出后的 orphan 引用保持和最终回收。 |
| GCC build | `BC03_VALIDATION_RISCV_LIFECYCLE_RV64_GCC_BUILD_FINAL.log` | GCC 10.2.0 对 `MODE=bc-fs-lifecycle-rv64` 的成功构建。 |
| 六组 ELF / INIT_VERIFY | Ubuntu QEMU 串口输出（本轮会话中提供） | 包含六个 ELF 专项 PASS，以及 malformed ELF、分配失败回滚、W^X/栈边界、BSS 清零、INIT 退出状态 7 和页回收检查。当前没有可确认的 A 侧独立日志文件名。 |

### C 最新文件系统接口兼容性复核（待 C 确认）

BC-03 当前记录的接口基线为 C 的 `fs_root()`、`inode_get/put()`、`file_get/put()`，对应已知交付记录 `1559721` 与接口同步记录 `5fc7f62`。A 对固定提交的 BC03 验收通过，不等于自动证明它已与 C 最新接口修复版本一致。

C 仍需给出最新修复的分支/提交号及变更文件，并核对函数签名、引用计数语义、对象所有权、错误返回、锁约束和结构体布局。完成前，本报告将此项标记为 **PENDING_C_REVIEW**，不虚构“已兼容”结论。若比较发现接口或语义变化，应在集成最新 C 修复后重跑受影响的 Host、GCC build 和 RV64/QEMU 验收。

> 本报告原始审查章节保留提交前时点的技术记录；其 A 审阅状态及提交策略已由上方 2026-12-17 更新覆盖。当前结论以固定提交及 A 的独立复测反馈为准。

## 原始审查范围与当时 Git 基线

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

BC-03 调用 C 已交付的 `fs_root()`、`inode_get/put()`、`file_get/put()`；没有修改 `kernel/fs.c` 或 `drivers/virtio_blk.c`。`mm/elf.c` 的空 `PT_LOAD` 兼容性改动属于 A 的 ELF 加载边界，已通过独立代码提交 `8d57504` 提交；A 已在最终固定提交 `7ac149862dad7eddce493ce54be95a894faf770c` 上独立复测并明确认可。该修复与 BC-03 文件系统生命周期生产代码保持独立提交。

## 验收证据

- Host：`BC03_VALIDATION_HOST_TESTS_FINALIZATION.log` 记录 48 项测试、11.308s、`OK`。其中测试内部打印的 `ENV_ERROR` JSON 是预期负例，测试本身结果为 `ok`。
- RV64/QEMU：`BC03_VALIDATION_RISCV_LIFECYCLE_FINAL.log` 包含真实磁盘文件附加 INIT FD、Fork cwd/FD 继承、子进程 Exit/Wait、父进程退出后的 orphan 引用保持及最终回收等全部 PASS 标记；记录中未发现 FAIL/PANIC。
- GCC：`BC03_VALIDATION_RISCV_LIFECYCLE_RV64_GCC_BUILD_FINAL.log` 记录 `riscv64-unknown-elf-gcc 10.2.0` 对 `MODE=bc-fs-lifecycle-rv64` 的成功构建，生成 INIT ELF 和 Kernel ELF。
- INIT 构造失败回滚的动态覆盖来自 Host helper 自测及配置测试；当前 QEMU workload 没有故意注入 `proc_publish_runnable()` 失败，因此不能声称该失败分支已在 QEMU 上端到端触发。
- `BC03_FILE_MANIFEST.sha256` 在本轮脚本执行后重新计算，覆盖最终文档、审查快照、测试日志、GCC 构建日志和源码文件；清单不对自身计算哈希。

## 范围边界

本次真实文件系统生命周期在 `bc-fs-lifecycle` 和 `bc-fs-lifecycle-rv64` 专用模式中验证。默认 `MODE=normal` 尚未定义 `B_C_FS` 或链接 `kernel/fs.c`，因此不属于本次交付结论。OPEN/READ/WRITE/CLOSE/DUP/PIPE/CHDIR/MKDIR/UNLINK 等系统调用和磁盘 EXEC 留待后续阶段。

## 原提交前审查时的策略记录（历史）

1. 本节记录的是提交前的历史策略，相关状态已由后续提交更新：ELF 修复已独立提交，A 已确认认可；文档已提交到 `dev-B-C-phase2-integration`。
2. 当前固定基线为 `7ac149862dad7eddce493ce54be95a894faf770c`，代码修复提交为 `8d57504`，文档提交为 `7ac1498`。
3. 默认 `MODE=normal` 是否在团队最终集成中承载 C 文件系统生产路径，仍应按后续架构/集成决策处理；本报告只认定 A 已确认的 normal 启动复测结果，不据此扩大 BC-03 文件系统集成范围。
4. C 最新接口修复与 BC-03 当前接口基线的差异复核仍待 C 给出固定提交号和逐项结论。
