# B P2-04：真实 RV64 Exec 核心专项验收

## 固定基线与工作区约束

- 基线：H2X6 `099c8604baf6e01babff9aed95c3f9670ab61e48`。
- 目标分支：`dev-B-exec-h2x6`。
- 本补丁只增加 `MODE=exec-probe` 测试模式和测试程序。
- 不修改 `proc_exec_commit()`、`proc_exec_image()`、`as_load_elf()` 的生产实现。
- 不修改 H2、`dev-B-phase2`、`dev-B-phase3` 或 B/C 联调工作区。

## 测试范围

测试从真实 U-mode 初始进程发起 `SYS_EXEC`，进入 A 的真实 U Trap、B 的 syscall dispatcher、`proc_exec_image()`、`as_load_elf()` 和 `proc_exec_commit()`，然后通过 A 的正常用户态返回路径进入新 ELF。

测试专用路径适配器把固定路径映射到内嵌 ELF：

- `/missing`：返回 `-ENOENT`，旧进程继续执行。
- `/bad-elf`：向 `proc_exec_image()` 提供损坏 ELF，预期 `-ENOEXEC`，旧绑定不变。
- 无效路径地址：预期 `-EFAULT`，旧绑定不变。
- `/exec-target`：加载内嵌目标 ELF。
- `/exec-target` 连续成功四次：验证 argv、PID、内核栈、TrapFrame/aspace 配对和页面回收。

目标 ELF 检查 argc/argv、字符串内容及每次新映像的 BSS 清零。最后执行 3 Tick 睡眠、检查 uptime 和 PID，再以状态 42 退出，以覆盖 Exec 后的硬件时钟/调度路径。

## 重要边界

这是 Exec 进程替换核心的真实 RV64/QEMU 测试，不是磁盘路径 Exec 验收。`MODE=exec-probe` 下的路径适配器使用内嵌 ELF，不访问 C 的 `namei()`、`fs_read()` 或磁盘文件。

生产 `MODE=normal` 不定义 `H2_EXEC_PROBE`，`SYS_EXEC` 仍保持 `-ENOSYS`，等待 C 文件系统接口完成审查和集成后再接入真实路径读取。

## Ubuntu 复现

在 `~/LitheOS-B-P2-04` 执行：

```bash
# 确认独立工作区和基线
git branch --show-current
git rev-parse HEAD
git status -sb

# 应为 dev-B-exec-h2x6，HEAD 为 099c860；先保存已有工作区状态

git diff --check
python3 -B -m unittest discover -s tests -p 'test_*.py' -v

# 构建专项内核及两个用户 ELF
make -B MODE=exec-probe

# 手动启动 QEMU 专项测试
make -B MODE=exec-probe run
```

预期串口关键标记：

```text
Exec probe: invalid path pointer rollback PASS
Exec probe: missing path failure preserved old image PASS
Exec probe: malformed ELF rollback PASS
Exec probe: replacement 1 PID and kernel stack preserved PASS
Exec probe: replacement 2 PID and kernel stack preserved PASS
Exec probe: repeated image page recovery PASS
Exec probe: replacement 3 PID and kernel stack preserved PASS
Exec probe: replacement 4 PID and kernel stack preserved PASS
Exec probe: argv and fresh BSS validation PASS
Exec probe: timer after replacement PASS
Exec probe: four successful replacements and page recovery PASS
H2: exec probe PASS
Init: user exit status 42
```

看到成功标记后，QEMU 会继续停在 Idle/WFI；按 `Ctrl+A`，再按 `X` 退出。测试结果必须以完整串口日志和无 panic 为准。

## 验收声明

补丁生成环境已完成 Host 36/36 回归、Exec probe 的 RV64 Clang 编译链接、两个用户 ELF 检查及内核未定义符号检查。补丁生成环境没有 QEMU，因此尚未声称 QEMU 运行通过；真实 U-mode Exec 结果必须由团队 Ubuntu/QEMU 环境执行并保存。
