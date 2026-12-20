# H2 第四次交接：用户态 Fork、Wait 与退出回收

开发基线：562c187ed5a06b94fc9e37727fb78969f529b70b。B 基线 d6483b2。

## 测试路径

本轮修改 Makefile，新增 tests/h2_fork.c 和 tests/h2_fork_probe.S。使用 H2 的用户态返回路径、硬件时钟、地址空间和 B 的进程管理实现。父进程从 Fork 得到子 PID，子进程得到 0。子进程把用户栈标记从 123 改为 456 并睡眠 3 Tick。观测点检查父子进程同时阻塞、用户栈物理页及数据不同，核对内核栈、Trapframe 和地址空间独立。

父进程第一次 Wait 指向只读代码页，预期 -EFAULT；改用可写栈地址后成功获取子 PID 和退出状态；再次 Wait 返回 -ECHILD。正常子进程将自身 PID 用作退出状态。异常用例在 U 态执行非法指令，父进程收到 258（0x100 + 2），内核继续执行。另一个回归模式 h2-irq-fault 在 S 态故意触发非法指令，只有该模式预期 fatal kernel trap。

子进程回收后检查其槽位为 UNUSED。父进程以 77 退出后保留 ZOMBIE 记录，检查其内核栈、地址空间和 Trapframe 已解绑、空闲物理页计数恢复到创建父进程前的基线。

## 复现与边界

在项目根目录分别运行 `make -B MODE=h2-fork run` 和 `make -B MODE=h2-fork-fault run`。单核 RV64 QEMU virt，128 MiB，OpenSBI，Sv39。观察 `H2: fork page recovery PASS` 后按 Ctrl-A X 退出。共 12 组，包含前一轮 10 组。证据在 docs/evidence/H2_FORK_WAIT/，run.json 为原运行摘要，scheduler.log 为调度器反汇编节选。

限空 FD、空 cwd。未验收文件引用继承、非空 cwd 回收、多核及长时间压力场景。normal 是基础启动回归。
