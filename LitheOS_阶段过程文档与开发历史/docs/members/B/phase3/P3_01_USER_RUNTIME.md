# P3-01：基础用户态系统调用运行库

## 目标

在不修改 A 的 Trap、trampoline、用户返回或 ELF 装载实现的前提下，为 B 的用户程序提供一层最小 C 运行库，封装当前内核已经实现的 V1 系统调用：

- `getpid()`：当前进程 PID。
- `sleep(ticks)`：按内核 Tick 睡眠。
- `uptime()`：读取内核 Tick 计数。
- `ps(dst, capacity)`：读取 `procinfo_v1` 进程快照。
- `exit(status)`：非返回式退出。

接口位于 `user/include/ulib.h`，实现位于 `user/syscall.c`。系统调用号和数据结构继续复用 `include/uapi/`，不复制或重新编号 ABI。

## ABI 约定

- `a7` 传系统调用号。
- `a0` 至 `a5` 传参数。
- `a0` 返回结果。
- 错误按负 errno 返回。
- `exit()` 调用 `SYS_EXIT`；若内核错误地返回，用户态执行 trap，避免伪装成正常返回。

启动入口 `user/crt0.S` 在 `main()` 返回后调用 `exit()`，使正常退出也经过同一套用户态封装。

## 构建与静态验收

在仓库根目录执行：

```bash
make -C user clean
make -C user check inspect embed
```

新增 `syscall_probe.elf`，用于覆盖 getpid、uptime、sleep、ps 的链接与 ELF 检查。它通过返回码表达检查结果，不依赖尚未实现的 `write` 或文件系统调用。

`make -C user check` 会分别运行现有 ELF 检查器检查 `init.elf` 和 `syscall_probe.elf`。`embed` 仍只嵌入 `init.elf`，保留 A 侧既有 `_binary_init_elf_*` 符号约定。

根目录 Host 测试新增：

```bash
python3 -B -m unittest discover -s tests -p 'test_user_syscall_runtime.py' -v
```

## 验收边界

本交付完成用户态封装、目标 ELF 构建规则和静态 ABI/ELF 检查准备。`syscall_probe.elf` 尚未由正式启动路径装载执行，因此不能据此声称 U-mode 系统调用运行验收通过。

真实 U-mode 执行仍需 A 的正式 ELF 装载/启动入口接入。当前 H2 专项测试已经验证过的用户 Trap、定时器、Fork/Wait 路径不在本补丁中修改。

本补丁不实现 `open/read/write/close/dup/pipe/chdir/exec/sbrk` 等尚未完成的系统调用，也不依赖 C 第二阶段文件系统。
