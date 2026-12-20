# P3-02：生产用户态启动集成

## 目标

在保留现有 H2 专项构建模式的前提下，增加独立 `MODE=phase3` 生产启动路径，完成：

1. 静态 ELF64 little-endian RISC-V `ET_EXEC` 装载。
2. 用户代码、只读数据、可写数据及 BSS 映射。
3. 用户栈和初始 `argc/argv` 状态建立。
4. B 进程槽位预留、地址空间绑定、首次运行上下文准备和 RUNNABLE 发布。
5. 内核 Sv39、Trap、Timer、Scheduler 与 U-mode 首次返回链路接通。
6. 用首个用户进程验证 BSS、`getpid`、`uptime`、`sleep`、`ps` 和 `exit`。

本阶段不接入 C 文件系统；首个用户 ELF 通过构建时嵌入内核只读段提供，避免依赖尚未闭环的磁盘路径 `exec`。

## 主要实现

### ELF Loader

新增：

- `include/kernel/elf.h`
- `mm/elf.c`

加载器只接受静态 ELF64 little-endian RISC-V `ET_EXEC`，并检查：

- ELF 标识、类型、机器、版本和头部大小；
- Program Header 表边界；
- `PT_INTERP` / `PT_DYNAMIC` 拒绝；
- `PT_LOAD` 文件范围、`filesz <= memsz`、用户地址范围；
- `p_align` 合法性及地址/文件偏移对齐关系；
- W^X 和 writable-implies-readable；
- 不允许不同权限的 Load Segment 共用同一用户页；
- ELF entry 必须位于可执行 Load Segment 且按 RV64IMA 指令宽度对齐。

每个 Segment 以最终权限映射。内核通过页表 walker 获得物理页地址直接复制文件字节，不临时开放用户写权限；`page_alloc()` 提供的零页负责 BSS 清零。加载完成后建立 heap 边界、四页用户栈和空 `argv` 向量，并执行 `fence.i`。

### 初始进程

新增：

- `include/kernel/init.h`
- `kernel/init.c`

初始进程严格复用 B 的进程生命周期接口：

`proc_reserve_slot` → `as_load_elf` → `proc_bind_aspace` →
`proc_prepare_first_run` → `proc_publish_runnable`

任一构造步骤失败都会回滚地址空间和 EMBRYO 槽位，不发布半成品进程。

### 生产构建和启动

新增根 Makefile 模式：

```bash
make MODE=phase3
make MODE=phase3 run
```

该模式独立编译 A 的 Sv39、trampoline、Trap、Timer 和 context-switch 代码，以及 B 的进程、同步、RunQueue、syscall 和启动代码。用户 `init.elf` 通过 `user/Makefile embed` 生成只读嵌入对象。

启动顺序：

1. 关闭中断并完成早期页分配器初始化；
2. 安装内核 IRQ Trap Vector；
3. 初始化并启用 Sv39 内核页表；
4. 初始化 B 进程表；
5. 加载并发布初始用户进程；
6. 恢复内核 IRQ Vector 并启用 STIE；
7. 进入 B 的生产调度器。

原有 `normal`、H2、页表、地址空间和上下文切换测试模式不使用 `CONFIG_PHASE3`，不改变其源文件组合。

## 用户态验收程序

`user/init.c` 现在在同一首个 ELF 中执行：

- BSS 初始值检查；
- `getpid()`；
- `uptime()`；
- `sleep(1)`；
- `ps()` 并确认自身 PID 出现在快照中；
- 通过 `exit(7)` 返回成功标记。

生产模式下，内核对 PID 1 的退出状态输出：

```text
P3-02: init exit status=7; user syscall probe PASS
```

其他退出码输出 FAIL。该日志只证明用户程序通过其内置检查后返回，不替代后续更完整的用户程序/系统调用测试。

## 本地验证结果

当前交付工作区已完成：

- 新增 ELF Loader Host 测试：通过；
- 用户 `init.elf` 使用 Clang RISC-V target 编译、链接；
- `tools/check_user_elf.py`：通过；
- P3 生产内核涉及的 C 文件使用 Clang RISC-V target 编译：通过；
- P3 生产内核汇编文件编译：通过；
- 完整 P3 生产内核使用 LLD 静态链接：通过；
- `make -n MODE=phase3`：通过，构建依赖和命令展开正常。

当前执行环境没有 `riscv64-unknown-elf-gcc` 和 `qemu-system-riscv64`，因此尚未在本环境执行 GCC 10.2.0 构建或 QEMU RV64 实机式启动验收。Clang/LLD 编译链接不等同于指定 Ubuntu 工具链验收。

## Ubuntu 22.04.5 最终验收

在项目 Ubuntu 虚拟机、指定 GCC 10.2.0 / QEMU 6.2.0 环境中执行：

```bash
cd ~/LitheOS-B-phase3

make clean MODE=phase3
make MODE=phase3
make MODE=phase3 run
```

预期串口关键日志：

```text
P3-02: embedded init ELF loaded
P3-02: initial user process published
P3-02: starting production scheduler
P3-02: init exit status=7; user syscall probe PASS
```

看到最后一行后，说明首个用户 ELF 已进入 U-mode、完成内置系统调用检查并通过 `SYS_EXIT` 返回。QEMU 随后保持运行，由空闲调度器等待中断；可手动结束 QEMU。

未获得上述 Ubuntu/QEMU 原始串口日志前，不将 P3-02 标记为 RV64/QEMU 运行验收完成。
