# P3-03-B01：生产 INIT 用户态堆与进程控制系统调用闭环

## 1. 任务定位

本工作包是 B 第三阶段可独立推进的第一项增量工作，不依赖 C 当前第二阶段 C01—C06 文件系统修复，也不要求 A 修改生产代码。

当前基线：B `dev-B-phase3`，提交 `68391fc16b8b373c0d180d0c147d8bcb439c4bd8`。

本工作复用当前分支已有的生产架构路径：
- A 提供的 `arch_user_trap_handler`、`arch_user_return`、`arch_context_switch`、Timer 和 Sv39 地址空间实现；
- A 的 `as_resize_heap()`，负责用户堆页映射、解除映射及失败时保持 break 不变；
- B 已实现的 `proc_fork()`、`proc_wait()`、`proc_exit()`、`syscall_dispatch()`；
- B 已有的 `proc_exec_commit()` 与 ELF Loader 不在本工作范围内。

## 2. 本次实现

### 2.1 SYS_SBRK 生产分发

在 B 的 `kernel/syscall.c` 中实现 `SYS_SBRK`：
- 从当前进程获取借用的地址空间；
- 将有符号 delta 传给 A 的 `as_resize_heap()`；
- 成功时返回调整前的 break；
- 失败时原样返回负 errno；
- 无当前进程返回 `-EAGAIN`，当前进程没有地址空间返回 `-EINVAL`。

不重复实现页表、物理页分配或堆边界算法。

### 2.2 用户态运行库扩展

新增三个公开封装：
- `pid_t fork(void);`
- `pid_t wait(int *status);`
- `int64_t sbrk(int64_t delta);`

封装继续使用冻结的 UAPI 系统调用号及 `a7` syscall number、`a0-a5` 参数、`a0` 返回值 ABI。

### 2.3 生产 INIT 端到端验收

更新生产 `user/init.c`，保留原 P3-02 最终退出状态 7，并增加：
- `sbrk(0)` 查询初始 break；
- 正向扩展、写入和负向收缩；
- 堆下界与超大扩展失败检查；
- `fork()` 父子双返回；
- 子进程验证继承的堆内容、修改私有副本并以 42 退出；
- 父进程先用 RX-only 文本页作为 wait status 地址，验证 `-EFAULT` 不消费 Zombie；
- 再以有效 status 地址 wait，验证返回 PID 和退出状态；
- 验证父进程堆数据未被子进程修改；
- 验证子进程回收后再次 wait 返回 `-ECHILD`；
- 验证 `ps` 中只剩初始进程。

该验收运行在生产 `MODE=phase3` 的内嵌 INIT 路径，不把独立 `h2-fork` 测试模式的结果替代生产启动验收。

## 3. 明确不在本工作包内

- 不修改 C 的 `fs.c`、`fs.h`、inode/file 生命周期或磁盘格式。
- 不实现 FD、cwd、OPEN、READ、WRITE、CLOSE、DUP。
- 不实现真实磁盘 `SYS_EXEC`；生产磁盘 `SYS_EXEC` 仍保持 `-ENOSYS`。
- 不实现 indirect block 或扩大 C 的 4KB 文件上限。
- 不修改 A 的 VirtIO、Trap、Timer、页表或架构生产代码。
- 不修改 `proc_fork()`、`proc_wait()` 的进程资源继承策略；非空 FD/cwd 仍受现有保护。
- 不实现 PIPE、Shell、重定向。

## 4. 修改文件

| 文件 | 责任 | 改动 |
|---|---|---|
| `kernel/syscall.c` | B | 接通 `SYS_SBRK` |
| `user/include/ulib.h` | B | 声明 fork/wait/sbrk |
| `user/syscall.c` | B | 新增三个用户态封装 |
| `user/init.c` | B | 增加生产 INIT 堆与 fork/wait 验收 |
| `Makefile` | B | 将 errno 头文件纳入 INIT ELF 构建依赖 |
| `user/Makefile` | B | 补充 INIT 对公开头文件的依赖 |
| `tests/host_include/kernel/mm.h` | B 测试支持 | 声明 as_resize_heap 测试接口 |
| `tests/syscall_host_selftest.c` | B 测试 | 验证 SYS_SBRK 参数、旧 break 返回和错误传播 |
| `tests/test_user_syscall_runtime.py` | B 测试 | 验证用户态 API 和生产 INIT 测试路径 |

## 5. 初步验证状态

在生成本工作包的非 Ubuntu 目标环境中已执行：
- 修改后的 `test_syscall_host.py`：1/1 PASS；
- 修改后的 `test_user_syscall_runtime.py`：7/7 PASS；
- 排除环境敏感 `test_boot_runner.py` 后的其余测试：35/35 PASS；
- Clang RISC-V target 编译 `kernel/syscall.c`、`user/init.c`、`user/syscall.c`：通过；
- 使用 Clang/LLD 生成 INIT ELF：通过；
- `tools/check_user_elf.py` 检查新 INIT ELF：通过，ELF64 RISC-V ET_EXEC、入口 `0x1000`、2 个 LOAD 段、静态镜像。

全量 Python 测试在该环境中有 6 项 `test_boot_runner.py` 因子进程运行时间超过测试时限而返回 TIMEOUT；本环境不是团队 Ubuntu 22.04.5 / GCC 10.2.0 / QEMU 6.2.0 验收环境。因此本工作包不宣称全量测试通过，也不宣称 RV64/QEMU 生产验收通过。

## 6. Ubuntu 22.04.5 必须执行的验收

```bash
cd ~/LitheOS-B-phase3

git branch --show-current
git status -sb

git diff --check

python3 -B -m unittest discover -s tests -p 'test_syscall_host.py' -v
python3 -B -m unittest discover -s tests -p 'test_user_syscall_runtime.py' -v
python3 -B -m unittest discover -s tests -p 'test_*.py' -v

make clean MODE=phase3
make MODE=phase3

riscv64-unknown-elf-readelf -h -l build/phase3/init.elf
riscv64-unknown-elf-readelf -h -l build/phase3/kernel.elf

set -o pipefail
make MODE=phase3 run 2>&1 | tee build/phase3/p3-03-b01-user-process-runtime.log
```

预期最终串口必须保留：
- `Init: embedded ELF published`
- `H2: starting scheduler`
- `Init: user exit status 7`
- `P3-02: init exit status=7; user syscall probe PASS`

还需观察无 PANIC、无异常退出，并结合 INIT 的退出状态 7 确认新增堆/Fork/Wait 检查全部通过。若缺少任一证据，不得标记 RV64/QEMU 验收 PASS。

## 7. AB 协作方式

本工作包的代码改动由 B 独立完成。A 可对以下现有架构接口进行代码审查和联合验收：
- U-mode ecall 入口与 EPC 推进；
- Fork 子进程首次用户态返回；
- 定时器中断与调度器切换；
- `copyout()` 对 RX-only 地址的拒绝；
- 地址空间 clone、堆页复制与退出回收。

A 不需要为本工作包修改生产架构代码。C 不参与本工作包，也不需要提前完成第三阶段任务。

## 8. 完成定义

只有同时满足以下条件，才可将 P3-03-B01 标记为完成：
1. Ubuntu GCC 10.2.0 生产构建成功；
2. 全量 Python 自动化测试通过；
3. QEMU 6.2.0 生产 `MODE=phase3` 启动通过；
4. INIT 的堆边界、父子地址空间隔离、wait EFAULT 重试、退出状态及子进程回收检查通过；
5. 保存全量测试日志、生产构建日志、ELF 检查日志和原始串口日志；
6. Git diff 仅包含本工作包 B-owned 文件，经审查后提交并推送 `dev-B-phase3`。
