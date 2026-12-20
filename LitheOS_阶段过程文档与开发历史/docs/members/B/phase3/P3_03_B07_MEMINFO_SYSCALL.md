# P3-03-B07：用户态内存信息系统调用

## 1. 工作包定位

本工作包由成员 B 独立负责，在既有 `meminfo_v1` ABI 和 A 已提供的 `mem_stats()` 内核接口基础上，接通 `SYS_MEMINFO` 的生产用户态调用链。

## 2. 实际缺口

当前 UAPI 已冻结 `SYS_MEMINFO=20`，`meminfo_v1` 结构及字段偏移已有静态断言；A 的页分配器已实现 `mem_stats()`。但 `kernel/syscall.c` 对 `SYS_MEMINFO` 仍返回 `-ENOSYS`，用户态运行库也没有 `meminfo()` 包装。

## 3. 实现范围

- B：在 syscall dispatcher 中取得内核快照，并通过当前进程地址空间 `copyout()` 返回用户态。
- B：增加 `meminfo()` 用户态包装。
- B：生产 INIT 检查版本、结构大小、页数关系及无效用户指针的 `-EFAULT`。
- 不修改 UAPI 编号、结构布局、A 的 `mm/page.c` 或 C 的文件系统。

## 4. 所有权与边界

`mem_stats()` 由 A 的内存分配器实现，本工作包只消费该接口；不修改 A 代码。`SYS_FSSTAT`、文件描述符和文件系统调用仍等待 C 的文件系统 API，不在本工作包范围内。

## 5. 验收

在团队 Ubuntu 22.04.5 / GCC 10.2.0 / QEMU 6.2.0 环境中执行全量 Python 测试、`make -B MODE=phase3`、ELF 检查及 `make MODE=phase3 run`。生产串口应保留既有 P3-02、B01、B02、B03 PASS 标记，并新增 `P3-03-B07: meminfo syscall PASS`。无效用户地址必须返回 `-EFAULT`，不得触发内核 PANIC。
