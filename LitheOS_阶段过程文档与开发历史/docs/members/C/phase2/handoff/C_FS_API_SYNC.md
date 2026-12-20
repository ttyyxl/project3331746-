# C 侧文件系统接口同步（B 联调用）

日期：2026-12-16（按 A 的 C01–C06 任务书修复后更新）。分支 `dev-C-fs-api`，最新提交 `d097c0e`。
本文按 B 提出的四个问题逐条核对**真实生产代码**（`include/kernel/fs.h` + `kernel/fs.c`），不是设计文档；提交位置见第 6 节。

## 0. 总览

| B 的需求 | 状态 | 接口 |
|---|---|---|
| 1. 对象创建 / 引用计数 / 释放 | ✅ 就绪 | `file_alloc` / `file_get` / `file_put` / `inode_get` / `inode_put` |
| 2. 打开 / 读 / 关闭 | ✅ 就绪（本轮新增） | `fs_open` / `fs_close` / `fs_fread` / `fs_fwrite` / `fs_pread` |
| 3. cwd 获取 / 继承 / 释放 | ✅ 生命周期用现成原语 | B 的 PCB 存 `struct inode*` + `fs_root()` + `inode_get/put` + `fs_isdir` |
| 4. 统一读写抽象 | ✅ 对象模型就绪 | `fs_fread` / `fs_fwrite` 即 file 级统一读写；pipe 建议 B 独立结构 |

## 1. 对象模型与引用计数（就绪）

```c
struct inode { uint32_t ino; int ref; int valid; struct dinode_v1 disk_inode; };
struct file  { struct inode *ip; uint32_t offset; int ref; int readable; int writable; };

struct file*  file_alloc(void);   /* 分配空文件对象 ref=1, ip=0, 五字段完整重置 */
void          file_get(struct file *f);
void          file_put(struct file *f);   /* ref->0 时自动 inode_put(f->ip) */
void          inode_get(struct inode *ip);
void          inode_put(struct inode *ip);/* ref->0 时 iupdate 写盘并回收缓存槽 */
```

关键语义：
- **fork 继承 FD**：子进程 FD 表复制指针后 `file_get(f)`；**exit 释放**：逐个 `file_put(f)`。引用到 0 自动落盘回收，B 无需感知 inode。
- `file_alloc` 返回的对象**不带 inode**；绑定时调用者必须自己 `inode_get(ip)`（因为 `file_put` 最后一次释放才会 `inode_put`）——`fs_open` 已封装这一步，B 直接用 `fs_open` 即可。
- 表是**全局静态** `MAX_INODES=32`（inode_table / file_table 同尺寸），非 per-process、非动态分配；V1 单核、内核态不让出，refcount 无需原子。**同时打开上限 32 项**，`create` 满时返回 0（已验证）。
- 根目录 inode 由 `fs_init` 持有全生命周期引用（ref 恒为 1，常驻不回收）。

## 2. 打开 / 读 / 关闭（就绪，本轮新增）

```c
struct file* fs_open(char *path, int writable);   /* 打开已存在文件，成功 file* ref=1；拒目录/不存在 */
void fs_close(struct file *f);                    /* 关闭：= file_put，ref 归零时自动 inode_put */
int fs_fread(struct file *f, void *dst, uint32_t n);  /* 用 f->offset 读并推进 */
int fs_fwrite(struct file *f, void *src, uint32_t n); /* 用 f->offset 写并推进 */
int fs_pread(struct file *f, uint64_t offset, void *dst, uint32_t n); /* 定点读，不动 f->offset */
```

语义细节：
- `fs_open` 把 `namei` 的 ref **转交**给 file 对象——B 只需 `fs_open` 一次 + `fs_close` 一次，引用完全对称。
- `fs_fread/fs_fwrite` 失败（越界返 0 / -EFBIG / -EBADF）**不推进** offset，只有实际读写字节数 > 0 才推进。
- `fs_pread` 供 exec "先读 ELF 头再回头读 program header" 的场景；顺序读写用 `fs_fread`。
- 底层（如需自己控制 offset 语义）：`namei(path, 0, name)` 拿 `struct inode*` + `fs_read(ip, offset, dst, n)` / `fs_write(ip, offset, src, n)`。
- **`fs_unlink` 在 inode 仍有外部引用时返回 `-EBUSY`**（判据 `ip->ref > 1`，覆盖打开中的 file、进程 cwd 及其他 inode 持有者）。**B 注意**：进程 cwd 所在目录不能删除，删之前必须先 chdir 离开或等进程退出，否则拿到 `-EBUSY`。

## 3. cwd：生命周期用现成原语，C 侧无 per-process 状态

C 没有进程抽象，**cwd 指针存在 B 的 PCB 里**，类型 `struct inode*`：

```c
/* fork：子进程复制父进程的 cwd 并增引用 */
p_child->cwd = p_parent->cwd;
inode_get(p_child->cwd);          /* 父进程自己的引用不动 */

/* exit：释放自己那份 */
inode_put(p->cwd);  p->cwd = 0;

/* chdir（B 的 syscall 层两行即可，C 已备好零件） */
struct inode *ip = namei(path, 0, name);
if (ip && fs_isdir(ip)) { inode_put(p->cwd); p->cwd = ip; }   /* namei 带回的 ref 转交 */
else if (ip) inode_put(ip);                                   /* 非目录：退回 */

/* 获取： */
struct inode* fs_root(void);   /* 借用指针，不加 ref，常驻 */
int fs_isdir(struct inode *ip);  /* 目录返 1，供 chdir 判定，不要跨模块直读 disk_inode */
```

新进程的 cwd 初始值用 `fs_root()`（借用，可直接赋值给 PCB 字段，exit 时 put 一句即可——多 put 不出错，根目录永不被回收）。

## 4. 统一读写抽象

`struct file` 已含 `offset / ref / readable / writable`；`fs_fread` / `fs_fwrite` 就是 **file 对象级统一读写**——B 的 `sys_read` / `sys_write` 直接转发即可，不用碰 `f->ip`。只读/只写方向由 `fs_open` 的 `writable` 参数定，违规方向返 `-EBADF`。

**Pipe 建议 B 自建独立结构**（契约 B04 本就是 B 的端点语义）：FD 表项存 `kind(file/pipe) + 指针` 做联合分发，不要扩展 C 的 `struct file`——C 的 file 与 inode 引用强绑定，混进来 pipe 语义会破坏 `file_put` 的自动回收。

## 5. V1 限制与错误语义（B 必须知道）

**返回值语义**（`fs_read` / `fs_write` / `fs_fread` / `fs_fwrite` / `fs_pread`）：成功返回实际字节数（≥0），0 表示 EOF 或 n==0；`-EINVAL` 参数非法（空指针等），`-EIO` 读盘失败，`-EFBIG` 超出 4KB，`-EBADF` 方向不符或 file 非法。B 的 syscall 层必须区分负值与 0。

- **文件上限 4KB**（8 直接块），`fs_write` 超限返 `-EFBIG`；`dinode_v1.indirect` 字段已预留但**未实现**——ELF 若超 4KB 需 C 先扩（见第 7 节）。无文件权限位，`type==1` 即普通文件。
- **目录上限 128 项**（8 块 × 16 槽），`dir_link` 满返 `-ENOSPC`。
- **只支持单级路径**：`namei` / `fs_open` / `create` 拒绝 `"/a/b"`、空路径、超长名（>27 字符）。exec 的路径请用 root 下的单级名（如 `/init`）。
- 全局表共 32 槽（file + inode 各一），FD 数量受此约束。

## 6. 对应文件与提交（dev-C-fs-api 分支）

| 内容 | 文件 | 提交 |
|---|---|---|
| 磁盘布局常量与结构体 | `include/shared/fs_disk.h` | `f461a09`（首基线） |
| 全部 fs 接口声明（fs.h） | `include/kernel/fs.h` | `1559721`（本轮新增 6 个） |
| 全部 fs 实现（fs.c） | `kernel/fs.c` | `8f6796b` → `d2816d8` → `1559721` |
| 缓冲层（含缓存满驱逐） | `kernel/buf.c` | `0d1e696` |
| 验证块 tests 1–16 | `kernel/main.c` | `ada3ef6` |
| 验证块 tests 17–19 | `kernel/main.c` | `1559721` |
| 原始验收日志 | `docs/handoff/fs_api_acceptance_v1.txt` | `892d894` |

| 缓冲层错误处理 | `kernel/buf.c` + `include/kernel/buf.h` | `8dd1f93` → `c73eb20` |
| fs 修复（C02–C06） | `kernel/fs.c` + `include/kernel/fs.h` + `include/shared/fs_disk.h` | `44e1fe6` |
| 测试块 + MODE=fs 隔离 | `kernel/main.c` + `Makefile` | `d097c0e` |

**B 的固定联调起点：`d097c0e`**（含 C01–C06 全部修复）。若只需要最早的 6 个文件对象接口，可用 `1559721`。

### 本轮 C01–C06 对 B 的影响

| 变更 | 对 B 的影响 |
|---|---|
| `fs_init()` 由 `void` 改为 `int` | B 若自己调用需接收返回值：0 成功，`-EINVAL` 磁盘格式非法，`-EIO` 读盘失败 |
| `fs_unlink` 引用保护改判 `ip->ref > 1` | 进程 cwd 持有目录时返回 `-EBUSY`（比原先只查 file_table 更严格） |
| `fs_read` / `fs_write` 新增 `-EINVAL` / `-EIO` | syscall 层需把负值映射为用户可见错误，不能当作"读到 0 字节" |
| 测试需 `make MODE=fs` | 默认 `make` 不再跑测试（正式镜像干净），验证用 `make MODE=fs && make MODE=fs run` |

## 7. 剩余未完成项

以下为截至 `c4f8577` 的状态（本节随交付更新）：

| 项 | 状态 | 说明 |
|---|---|---|
| readdir / getdents | ✅ 已完成 | 导出 `fs_dir_foreach(dp, cb, ctx)`，回调风格，跳过 `.`/`..`/空槽 |
| 多级路径解析 | ✅ 已完成 | `path_parent()` 逐级解析，支持 `/a/b`、`.`、`..`、连续 `/` |
| `namei_at(start, ...)` | ✅ 已完成 | 便于 B 用进程 cwd 解析相对路径 |
| `fs_open` 创建语义 | ✅ 已完成 | 新增 `fs_open_create(path, writable)`（等价 O_CREAT），`fs_open` 语义不变 |
| `fsstat` | ⬜ 未实现 | 仅 B 需要 `df` 类统计时才加，避免引入无调用方的接口 |
| >4KB 文件（indirect 块） | ⬜ 第二阶段不做 | `dinode_v1.indirect` 已预留；扩容只改 `bmap`，磁盘格式与 mkfs.py 不变 |
| 日志模块（事务 + 崩溃恢复） | ⬜ 第 3 阶段 | 需先冻结 D7 布局 |

## 8. 建议联调顺序

1. **B 的 SYS_EXEC 接磁盘**：`fs_open(path, 0)` + `fs_pread` 分段读 ELF 头与段 + `fs_close`——现成可用，ELF 先控在 4KB 内，**不需要等 C 新 API**。
2. **B 的每进程 FD 表**：fd → `struct file*`；`sys_read`→`fs_fread`、`sys_write`→`fs_fwrite`、`close`→`fs_close`、`dup`→`file_get`。
3. **fork / exit**：FD 项 `file_get`/`file_put`；cwd 按第 3 节三行原语。
4. **pipe**：B 独立结构 + FD 层 kind 分发。
5. **C 并行**：>4KB 扩展（若 B 需要大 ELF，优先级最高）、readdir、多级路径。

## 9. 验收证据

- **C01–C06 批（`d097c0e`）**：`make MODE=fs` 干净镜像单次启动 **69 项 PASS / 0 FAIL**（2026-12-17 复核；源码 PASS 断言 71 处，其中 2 处为二次启动分支，首次不触发），覆盖根目录引用生命周期、外部引用 unlink、多块目录拒绝与完整回收、`fs_write` 溢出边界、bread 读失败 `-EIO`、bwrite 写失败保留 bno/data/dirty、CRC 错误与非法根 inode 拒绝初始化。日志留存于 VM 本地 `~/logs/C_stage2_upload6/`（`fs-build.log` / `fs-run.log` / `normal-build.log` / `normal-run.log`）。
- **隔离验证**：默认 `make` 构建零告警，`make run` 只输出 HB1、无任何 PASS/FAIL 测试行。
- 早期接口批（`892d894`）：`docs/handoff/fs_api_acceptance_v1.txt`，单次干净启动 `tests 1–19` 全 PASS。
- 交叉验证：两次干净启动结果一致；根目录填入 101/128 项触发 `-ENOSPC` 回滚与清理后重建。

## 10. 本轮新增与 BC03 集成结论（2026-12-17）

### 新增接口
- `fs_dir_foreach(dp, cb, ctx)`：回调风格目录遍历，跳过 `.` / `..` / 空槽，回调返回非零可提前终止。供 B 的 ls/sh 使用。

### 新增加固
- `fs_init` 增加根目录 `size` 校验：必须 512 字节对齐、1..8 块之间。原因：`dir_link` 扩容用 `direct[size/512]` 定位，size 异常时索引错位会把新块写进 `direct[0]`，静默覆盖根目录的 `.` / `..`。
- `dir_link` 扩容前校验 `size` 对齐与块数上限，异常直接返回 `-ENOSPC`，不再按截断索引写入。

### 验收结果
| 场景 | 结果 |
|---|---|
| `make MODE=fs` | **78 项 PASS / 0 FAIL** |
| 默认 `make` | 零告警 |
| `make MODE=bc-fs-lifecycle-rv64`（合入 BC 分支） | **10 项 PASS / 0 FAIL** |
| B 原版对照（同模式） | 10 项 PASS / 0 FAIL，**零回归** |

关键日志：`B/C FS: root inode loaded from disk PASS`、`B/C FS: init cwd reference attached PASS`、`Init: user exit status 7`。

### BC03 阻塞已解除
原阻塞根因是 B 侧 `mm/elf.c` 把空 PT_LOAD 段的跳过放在虚拟地址校验之后，导致 `p_vaddr = 0` 的空段被判为非法 ELF。B 已修复（`8d57504`）。
C 侧最新文件系统已合入 `dev-C-fs-on-bc2 @ cc41a8`：覆盖 buf.c / fs.c / buf.h / fs.h / fs_disk.h 五个文件 + main.c 中 `fs_init()` 改为返回值检查，Makefile 未改动。

### 验收流程注意
每轮 QEMU 验收前必须重建镜像，否则残留文件会让创建类用例失败：

```
rm -f base.img && python3 tools/mkfs/mkfs.py
```

### 后续（非本阶段必需）
- indirect 块（>4KB 文件）：BC03 已通过，说明 init ELF 未超 4KB，本阶段不需要
- 日志模块（第 3 阶段）

## 11. 第二阶段 C 侧交付闭环（2026-12-17）

### 本轮新增能力

| 能力 | 接口 | 关键实现 | 测试 |
|---|---|---|---|
| 多级路径 | 现有 `namei` / `create` / `fs_mkdir` / `fs_unlink` 全部支持 `/a/b` | 新增 `path_parent()`：逐级 `dir_lookup`，逐级 `inode_put`，支持 `.`、`..`、连续 `/`；根目录的 `..` 仍为根 | `PASS: 多级路径 绝对/相对/./.. 解析正确`、`PASS: 多级路径删除正确` |
| cwd 相对路径 | `namei_at(struct inode *start, char *path, struct inode **iparent, char *name)` | `namei()` 等价于 `namei_at(0, ...)`；`start` 非空且路径非绝对时从 start 解析 | 同上（用 `/m1` 作 start 解析 `"f"`） |
| O_CREAT | `struct file* fs_open_create(char *path, int writable)` | 先 `namei`，不存在再 `create(path, 1)`；只打开普通文件，目录返回 0 | `PASS: open_create 创建/复用/子目录正确` |

**向后兼容**：`fs_open`、`fs_write`、`fs_read`、`fs_unlink` 签名未变；唯一行为变化是"多级路径由拒绝改为支持"，原先断言"多级路径必须失败"的用例已改为"中间目录不存在必须失败"。

### 提交记录

| 分支 | 提交 | 内容 |
|---|---|---|
| `dev-C-fs-api` | `34c5527` | A 复核 5 项：超块字段校验、dir_link 遍历前 size 校验、fs_write 单一出口与失败回滚 |
| | `567e72a` | 多级路径 + `namei_at` |
| | `c4f8577` | `fs_open_create`（O_CREAT） |
| `dev-C-fs-on-bc2` | `c4260bd` | 同步 A 复核修复 |
| | `f28fd85` | 同步多级路径 + `namei_at` |
| | `27766c6` | 同步 `fs_open_create` |

`dev-C-fs-on-bc2` 的合并方式：以 `dev-B-C-phase2-integration` 为基，覆盖 `kernel/buf.c`、`kernel/fs.c`、`include/kernel/buf.h`、`include/kernel/fs.h`、`include/shared/fs_disk.h` 五个文件，`kernel/main.c` 只改 `fs_init()` 为返回值检查，**Makefile 与 B 的其它文件不动**。

### 验收证据（干净镜像、固定版本）

```
make MODE=fs                    PASS=87 FAIL=0    ~/logs/ocreat.log
make MODE=bc-fs-lifecycle-rv64  PASS=10 FAIL=0    ~/logs/bc03-ocreat.log
  B/C FS: root inode loaded from disk PASS
  B/C FS: init cwd reference attached PASS
  Init: user exit status 7
```

### 操作注意事项

- 每轮 QEMU 验收前必须 `rm -f base.img && python3 tools/mkfs/mkfs.py`，否则残留文件会让创建类用例失败。
- `make clean` 只清 `build/normal/`，切换模式或改动头文件后要 `rm -rf build/<mode>` 再编。
- 跨分支 `git checkout origin/<branch> -- <file>` 拉的是远端版本，本地未提交的修改会被覆盖，合并前先确认已提交。
