# H2 第二阶段 AB 联合开发第 4 次上传过程记录

## 一、上传信息

- 日期：2026 年 12 月 13 日（北京时间）
- 仓库：GitHub `ttyyxl/project3331746-`，分支 `H2`
- 开发基线：`562c187ed5a06b94fc9e37727fb78969f529b70b`（H2X3）
- B 联调基线：`d6483b29081fafab98157c393a9b2aa31bc5166a`
- 功能提交：`73f459bbde7fd18a81a208a81cefb04ffbca4efc`
- 提交说明：`test: validate real U-mode fork, wait, exit and resource reclamation on RV64`
- 本记录单独提交，提交说明为 `H2X4`。

## 二、开发与联调过程

H2-05A 核对源码包中 125 个文件的 SHA256。B 的 proc_fork 创建子进程，调用 as_clone 复制用户地址空间，再将子进程 Trapframe 的 a0 设为 0。子进程首次运行时由 fork_first_user_return 调用 A 的 arch_user_return。父进程经系统调用分发取得子 PID。

H2-05B 修改 Makefile，新增 tests/h2_fork.c 和 tests/h2_fork_probe.S。两组测试使用真实用户态系统调用、硬件定时器、调度器和地址空间实现，本轮未修改 B 的进程管理源码。

父进程在用户栈中写入 123 后执行 Fork。子进程校验继承值，改写为 456 并睡眠 3 Tick。父进程在 Wait 中阻塞。定时器观察点检查父子关系、阻塞状态、内核栈、Trapframe、地址空间及同一用户虚拟地址对应的物理页和数据。

父进程第一次 Wait 使用只读代码页接收状态，预期返回 -EFAULT。改用可写栈地址后再次等待，核对子 PID 和退出状态；回收后再次 Wait，预期返回 -ECHILD。正常路径让子进程以自身 PID 退出；异常路径让子进程执行非法指令，父进程收到 258（0x100 + 2）。

## 三、验收结果

环境：Ubuntu 虚拟机，单核 RV64 QEMU virt、OpenSBI、128 MiB。运行目录：`build/h2-05b-20261213T151736700915Z`。本轮新增 2 组，复跑 10 组，合计 12 组全部通过。

| 模式 | 核对结果 |
|---|---|
| `h2-fork` | Fork 双返回、栈隔离、Wait 阻塞及重试、正常退出状态、空闲页数恢复 |
| `h2-fork-fault` | 子进程非法指令退出，父进程收到 258，回收检查通过 |
| `h2-user` | 两个用户进程完成 getpid、时间片轮转和恢复 |
| `h2-idle`、`h2-idle-paging` | 定时睡眠及唤醒、7 次 IRQ 对应 7 次 B 计时 |
| `h2-irq`、`h2-irq-paging` | 中断现场保护、周期计时及停表 |
| `h2-irq-fault` | S 态故意触发非法指令，按预期进入 fatal kernel trap |
| `context`、`context-paging` | 每组 33 轮上下文往返及栈恢复 |
| `normal`、`aspace` | 基础启动和地址空间生命周期回归 |

子进程被回收后槽位为 UNUSED。父进程以 77 退出，保留 ZOMBIE 记录；其内核栈、地址空间和 Trapframe 已解绑，空闲物理页数恢复到创建父进程前的基线。未将父进程 PCB 记为已回收。

## 四、归档与上传核对

- H2-05C：[验收证据](https://github.com/ttyyxl/project3331746-/tree/42b37f3f9f7378bdcdf0a373896f0e52f2b35563/docs/evidence/H2_FORK_WAIT) 共 53 个文件，含原始运行摘要、串口、构建、符号记录及哈希清单。复现说明见[技术交接](../handoff/H2_FORK_WAIT.md)。
- `.gitattributes` 增加日志保护规则。暂存检查通过，核对 3 个源码及构建文件和证据清单的 SHA256。交付共 58 个文件，新增 2447 行，删除 1 行；Python 缓存未提交。
- 推送前执行 `git fetch origin`，`HEAD...origin/H2` 仅本地领先一条提交。执行 `git push origin H2`，远端从 `562c187` 更新到 `73f459b`。
- 推送后本地 HEAD 和 origin/H2 的完整哈希均与本记录中的功能提交一致。仅更新 GitHub H2。

## 五、后续工作

请 B 复核子进程首次返回、Wait 写回失败后的重试及退出资源归属。H2-06 需核对 normal 正式启动与专项模式的差异。当前场景限空 FD、空 cwd，非空文件资源的引用继承和释放待 C 提供接口后联合验收。
