# B P2-04：Exec 进程替换核心（独立交付阶段）

## 固定基线

- 源码基线：H2X6 `099c8604baf6e01babff9aed95c3f9670ab61e48`。
- 工作目标：在不修改 H2 的前提下，为 B 提供进程地址空间原子替换及 ELF image/argv 构建核心。
- 本次不接入 C 的文件系统分支，不改变 `SYS_EXEC` 当前 `-ENOSYS` 行为。

## 本次实现

### `proc_exec_commit(next, old_out)`

- 仅允许替换当前 `RUNNING` 进程。
- 校验新地址空间的借用 TrapFrame、当前旧地址空间/TrapFrame 配对、内核栈所有权。
- 拒绝空地址空间、当前空间自替换，以及已被其他进程持有的新空间。
- 在 `table_lock` 内一次性替换 `p->aspace` 和 `p->trapframe`。
- 不修改 PID、父子关系、状态、内核栈、FD/cwd 或统计字段。
- 成功后把旧地址空间交还 `old_out`，不在锁内销毁；失败时 `next` 仍由调用者持有。

### `proc_exec_image(image, length, argv_user)`

- 接收调用者已从文件系统读取到内核内存的 ELF 镜像；不自行解析路径或读取磁盘。
- 在旧地址空间仍有效时复制 NULL 结尾的 argv 指针数组及字符串。
- 最多 32 个参数，参数字符串总区使用单页暂存；超出限制返回 `-EFBIG`。
- 使用 A 的 `as_load_elf()` 创建候选地址空间；不重复实现 ELF 解析。
- 将字符串复制到新地址空间的四页 RW/NX 用户栈，并构建：`sp -> argc`、`sp+8 -> argv[0..argc-1], NULL`。
- 设置新 TrapFrame 的 `sp`、`a0=argc`、`a1=argv`，保留 ELF loader 设置的入口 `epc`。
- 所有失败均销毁候选空间并释放暂存页，旧进程绑定不变。
- 成功后调用 `proc_exec_commit()`，在内核页表已生效的前提下销毁旧空间；返回 0 表示旧 TrapFrame 已失效，调用者不得再访问它。

## 当前边界

- `SYS_EXEC` 仍返回 `-ENOSYS`。原因是本工作区的 H2X6 基线尚未集成 C 的 `namei/fs_read` 文件读取接口；本次不虚构路径解析或文件对象 API。
- 文件系统适配层后续需先从旧地址空间复制 path，再解析并读取完整 ELF 镜像，最后调用 `proc_exec_image()`。
- 当前实现是 B 的 Exec 核心，不宣称磁盘路径到用户程序替换已经端到端闭环。
- 单核 RV64 约束不变；`proc_exec_commit()` 不提供多核地址空间并发切换或 TLB shootdown。

## Host 验收

- `test_proc_exec_commit_host.py`：运行中进程的地址空间/TrapFrame 原子配对替换、重复替换、资源保留、重复所有权拒绝及旧空间由调用者释放。
- `test_exec_image_host.py`：argv 快照、空 argv、初始栈布局、寄存器设置、非法用户地址、参数上限、ELF 加载失败、copyout 失败、commit 失败及回滚。
- `test_phase2_linux_context.py`：Host 生命周期测试使用页对齐的测试 trampoline 符号；仅为 Linux 测试桩，不进入 RV64 构建。

## 复现

```bash
python3 -B -m unittest discover -s tests -p 'test_proc_exec_commit_host.py' -v
python3 -B -m unittest discover -s tests -p 'test_exec_image_host.py' -v
python3 -B -m unittest discover -s tests -p 'test_phase2_linux_context.py' -v
```

RV64 目标构建需在团队 Ubuntu 工具链环境执行；本交付生成环境不含 `riscv64-unknown-elf-gcc` 和 QEMU，不能据此声称已完成 QEMU 验收。
