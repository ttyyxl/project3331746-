# 成员 B 跨模块依赖闭环审计

## 2026-12-17 最终复测状态与证据补记

> 本节是当前有效状态；下方 2026-12-13 审计表及 2026-12-16 follow-up 保留为历史记录，不再代表最新状态。

### 固定版本与 A 独立复测结论

- 最终固定复测提交：`7ac149862dad7eddce493ce54be95a894faf770c`，分支：`dev-B-C-phase2-integration`。
- 该提交之前的 ELF 代码修复提交为 `8d57504 fix: handle empty ELF PT_LOAD segments`；本次固定提交 `7ac1498 docs: add BC03 and ELF review reports` 在其后补入审查文档。
- A 已在上述固定提交上完成独立复测，并明确认可空 `PT_LOAD` 最小修复。
- A 确认通过范围：Host、六组 ELF、`INIT_VERIFY`、BC03 RV64 真实文件系统生命周期、`MODE=normal` 启动。该结论仅适用于所列复测范围，不代表已合入 `main`，也不代表所有第二阶段以外的功能均完成。

### 构建环境与可复现参数

环境基线：Ubuntu 22.04.5、`riscv64-unknown-elf-gcc 10.2.0`、QEMU 6.2.0、OpenSBI v0.9；目标 ABI 为 RV64IMA / LP64。

RV64 生命周期专项构建使用：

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

内核链接参数包括：

```text
-nostdlib -nostartfiles -static -no-pie -Wl,--build-id=none
-Wl,-T,arch/riscv/kernel.ld
```

`INIT_VERIFY=1` 会额外启用 `tests/init_loader.c`、`H2_INIT_PROBE` 和 `page_alloc` 包装，以执行 ELF 拒绝/接受、分配失败回滚、W^X/栈边界以及 INIT 退出后的页回收检查。

另行执行了不带测试探针的专用生产配置构建：

```bash
make MODE=bc-fs-lifecycle BUILD=build/bc-fs-lifecycle-production
make MODE=bc-fs-lifecycle BUILD=build/bc-fs-lifecycle-production run
```

该配置构建实际 `user/init.c` 与生产内核，不链接 `tests/bc03_rv64.c`、`tests/init_loader.c`，用于区分测试专用探针和非探针生命周期启动。A 另确认 `MODE=normal` 启动通过；本报告不将专用 `bc-fs-lifecycle` 构建误写成 `MODE=normal`。

### 验收证据来源及边界

| 验收范围 | 证据来源 | 结论及边界 |
|---|---|---|
| A 独立复测 | A 对固定提交 `7ac149862dad7eddce493ce54be95a894faf770c` 的书面反馈 | 明确确认 Host、六组 ELF、INIT_VERIFY、BC03 RV64 真实文件系统生命周期及 normal 启动通过，并认可空 PT_LOAD 修复。A 的反馈未附逐项原始日志文件名，因此不虚构 A 侧日志路径。 |
| B Host | `BC03_VALIDATION_HOST_TESTS_FINALIZATION.log` | 48 tests，11.308s，`OK`；这是 B 保存的 Host 证据，不冒充 A 独立运行日志。 |
| B RV64/QEMU 生命周期 | `BC03_VALIDATION_RISCV_LIFECYCLE_FINAL.log` | 记录真实磁盘文件附加 INIT FD、Fork 继承、子进程 Exit/Wait、父进程退出后的 orphan 引用保持及最终回收。 |
| B GCC 构建 | `BC03_VALIDATION_RISCV_LIFECYCLE_RV64_GCC_BUILD_FINAL.log` | GCC 10.2.0 对 `MODE=bc-fs-lifecycle-rv64` 的成功构建证据。 |
| 六组 ELF 与 INIT_VERIFY 运行输出 | Ubuntu QEMU 串口输出（本轮会话中提供） | 六个 ELF 专项 PASS、malformed ELF、分配失败回滚/W^X/栈边界、真实 U-mode BSS exit 7 和页回收检查均有终端输出。当前 A 的独立复测反馈没有提供对应日志文件名。 |

六组 ELF 专项分别覆盖：空 `PT_LOAD` 位于 `vaddr=0` 时接受、空段无关字段处理、空段非法文件偏移拒绝、`p_filesz > p_memsz` 拒绝、纯 BSS 段映射并清零、没有可执行 `PT_LOAD` 时拒绝。上述是测试输出所覆盖的场景，不把六个场景扩大解释为完整 ELF ABI 兼容性测试。
| normal 启动 | A 的固定提交独立复测反馈 | A 明确报告通过；本报告不把 B 的专用模式输出替代为 normal 模式证据。 |

### C 文件系统接口版本复核状态

- BC-03 集成时使用的 C 引用接口来源仍记录为 `dev-C-fs-api` 的 `1559721`（文件对象接口交付）及 `5fc7f62`（接口同步记录）；BC-03 调用 `fs_root()`、`inode_get/put()`、`file_get/put()`。
- C 本轮仍需明确其“最新接口修复”的固定分支/提交号及变更文件，并与 BC-03 固定提交中的实际接口逐项比较，至少覆盖函数签名、引用计数语义、对象所有权、错误返回、锁约束及结构体布局。
- 在 C 提供最新提交号和差异结论前，**不能写成已完成最新版本兼容性复核**。目前只能确认 A 对 BC03 固定提交的独立复测通过；C 最新修复与 BC-03 使用版本之间的差异复核仍待 C 确认。
- 本次结论不代表已合入 `main`。是否需要在 C 最新修复上重跑联合验收，应由差异审查结果决定；若生产接口或语义有变化，必须重跑受影响的 Host、GCC build 和 RV64/QEMU 用例。


2026-12-13 · dev-B-phase2 · 836273e（父提交 15a156a、c4129ed）及本轮未提交工作区。生产状态按合并后的源码判定，未把其他引用、build 快照和 tests 替身计入生产实现。

## 2026-12-13 历史审计结论（保留原始时点）

> 以下表格反映 2026-12-13 的审计状态。FD/cwd 当时标记为 DEPENDENT_ON_C，已由后续 2026-12-16 BC-03 follow-up 更新；当前状态以本文顶部 2026-12-17 补记为准。

## 结论

| 范围 | 当前状态 | 余项 |
|---|---|---|
| B 调度、Idle、Tick 记账、时间片请求及消费 | 实现完成，Windows Host 协议通过 | 真实 WFI 与中断唤醒待 Ubuntu；用户中断入口 BLOCKED_BY_A |
| Fork 构造、失败回滚、父子返回值、首次运行保护 | 已接正式 syscall_dispatch，Host 协议通过 | 使用正式用户返回、运行下一条用户指令 BLOCKED_BY_A |
| Wait、Exit、孤儿、槽位复用 | 已接 main copyout；协议 Host 通过 | 新 Linux 真内存用例及 RV64 S 态运行均 NOT_RUN |
| 正式用户 Trap、硬件抢占 | BLOCKED_BY_A | 需要 A 提供实际生产链接、时钟、向量、共享映射及返回路径，不只是签名确认 |
| FD/cwd | DEPENDENT_ON_C | C 尚未提供引用操作；未来 B 还需实现引用获取、回滚、释放及 fd 分发 |

## A 内存接口的实际调用

| 正式签名 | 头文件 → 生产实现 | 输入、输出、错误和 B 接入 |
|---|---|---|
| void *page_alloc(void)、void page_free(void *page) | include/kernel/mm.h → mm/page.c | 预留栈和 PS 临时页，OOM 返回 NULL 转 -ENOMEM。只能释放持有的活页，错误或重复释放 panic。退出后在调度器栈释放 |
| int as_clone(struct aspace *src, struct aspace **out) | mm.h → mm/aspace.c | proc_fork 调用，成功返回 0 和新空间，复制用户页、EPC 和用户整数寄存器。失败返回负错误并清理部分构造，B 回收预留槽位 |
| struct trapframe *as_trapframe(struct aspace *as) | mm.h → mm/aspace.c | 绑定和返回校验借用指针；空输入返回 NULL，生命周期随 as_destroy 结束 |
| uint64_t as_satp(const struct aspace *as) | mm.h → mm/aspace.c | 活空间得到 Sv39 SATP，调用前必须保证有效。参考 A3 的返回层使用，B 测试比较父子 SATP，不自行写页表 |
| int copyin(struct aspace *as, void *dst, uint64_t src, size_t len) | include/kernel/uaccess.h → mm/uaccess.c | 用户源到内核目标，测试读取独立数据与状态，成功 0，错误 -EINVAL/-EFAULT |
| int copyout(struct aspace *as, uint64_t dst, const void *src, size_t len) | uaccess.h → mm/uaccess.c | Wait 和 PS 将内核数据输出到用户地址，先全范围验证 PT_U、写权限与边界再复制，失败返回负错误。Wait 保留 ZOMBIE |

上述接口已由 A 提供，B 无需重写。A 的缺项、参考声明和修改责任见 B_PHASE2_A_INTERFACE_REQUEST.md。C 的逐项状态见 B_PHASE2_C_INTERFACE_REQUEST.md。

## 本轮调用链与测试

- include/kernel/proc.h、kernel/proc.c 新增 proc_user_timer_return。检查保存状态的 SPP/SIE、实际 SIE、锁深度、RUNNING、TF 归属及内核栈。调用 proc_tick(true)，在释放表锁后消费待抢占请求，恢复后检查同一进程与帧。内核 Tick 仅计时和唤醒。事件来源和重装由 A 负责。
- Fork 的首次上下文经 proc_first_run_entry → fork_first_user_return → arch_user_return。只在子帧设置 a0=0，父 a0 由 syscall_dispatch 写入 PID。未二次推进 EPC，未修改冻结布局、SYS_EXEC 或 A/C 代码。
- Wait 的 wait_lock → table_lock 顺序未变。占用 ZOMBIE 后释放双锁再写回，失败解除占用允许重试。调度器先释放退出进程的执行资源，再独立回收 PCB。Linux 侧通过链接器检查 copyout 前无锁，再转调真实实现。
- tests/proc_timeslice_host_selftest.c 与 test_proc_timeslice_host.py 新增回调轮转、错误帧、SPP 和 SIE 负例。proc_fork_wait_host_selftest.c 新增非空 cwd 拒绝。
- tests/phase2_linux_context.c、test_phase2_linux_context.py 新增 LP64 Linux 验收。使用 ucontext、模拟页分配及中断状态，链接真实 sync、proc、syscall、runqueue、pt、aspace、uaccess。与 proc_phase2_rv64.c 共用 34 轮生命周期测试，覆盖双返回、隔离写入、阻塞续执行、只读及未映射写回、跨页无部分写入、ZOMBIE 重试、回收后查无旧 PID 和页数恢复。run_phase2_life.py 增加新回调符号检查。
- 本机 MSVC x64 直接编译运行 9 组 C 自测通过，三个回调负例均按预期 panic 并退出 90。libclang 使用临时类型声明进行了 RV64 和 Linux 目标语法检查，无诊断。未在 Windows 运行 Linux ucontext 或 GNU RV64 编译、链接、QEMU。注入 Tick 不代表用户硬件抢占。历史 A 六组联合证据未重跑。

（历史结论，已由 2026-12-17 的固定提交独立复测更新覆盖。）当时 B 的独立代码尚待 Ubuntu 验收；当前 A 已确认本报告顶部列出的固定提交复测范围通过。


## 2026-12-16 BC-03 follow-up

本节为后续进展补记，保留上方 2026-12-13 审计时点的原始判断，不回写历史结论。

- C 随后在 `dev-C-fs-api` 提供并实现了 `fs_root()`、`inode_get/put()`、`file_get/put()` 等引用接口；相关文件对象接口交付提交为 `1559721`，接口同步记录为 `5fc7f62`。
- B 以 `dev-B-exec-h2x6`（`258e269`）为第二阶段 Exec 基线，在独立 `dev-B-C-phase2-integration` 工作区集成真实 `kernel/fs.c`，未切换或修改 `dev-B-phase3`。
- BC-03 已实现 INIT cwd 持有、Fork cwd/FD 引用继承、失败回滚、调度器栈外 Exit 释放、Wait 和 Orphan Reaper 的最终 PCB 回收。
- INIT 构造失败收尾新增 `proc_drop_c_resources()`：在 `table_lock` 下摘除并清空 EMBRYO 的 cwd/FD 字段，锁外逐个执行 `file_put()` / `inode_put()`。Host 自测覆盖重复 FD 引用回滚；配置测试检查 `init_spawn_image()` 的失败路径调用顺序。
- 最终 Host 证据 `BC03_VALIDATION_HOST_TESTS_FINALIZATION.log`：48 tests，11.308s，`OK`。
- 最终 RV64/QEMU 证据 `BC03_VALIDATION_RISCV_LIFECYCLE_FINAL.log` 包含真实磁盘文件附加 INIT FD、两次 Fork 继承、子进程 Exit/Wait、父进程退出后的孤儿引用保持及最终回收等全部 PASS 标记。
- 证据边界：当前 RV64/QEMU 用例没有注入 INIT 的 `proc_publish_runnable()` 失败，因此 INIT 失败回滚的动态覆盖来自 Host helper 自测，QEMU 验收证明的是成功 INIT 构造及后续真实文件系统生命周期。
- 最终 GCC 构建证据：`BC03_VALIDATION_RISCV_LIFECYCLE_RV64_GCC_BUILD_FINAL.log` 记录了 GCC 10.2.0 对 `MODE=bc-fs-lifecycle-rv64` 的成功构建，INIT ELF 和 Kernel ELF 均已生成。此前的 `BC03_VALIDATION_RISCV_LIFECYCLE_BUILD.log` 是 Clang 17 的历史构建证据，不作为最终 GCC 构建依据。
- 构建范围：BC-03 的真实文件系统集成在 `bc-fs-lifecycle` / `bc-fs-lifecycle-rv64` 专用模式中验证；当前默认 `MODE=normal` 尚未定义 `B_C_FS` 或链接 `kernel/fs.c`。因此本节记录的是隔离模式下的进程资源生命周期闭环，不代表默认 normal 启动已切换为文件系统生产启动。

因此，上表中的 `FD/cwd DEPENDENT_ON_C` 是 2026-12-13 当时状态，已由 C 的引用 API 交付和 B 的 BC-03 集成工作推进闭环；OPEN/READ/WRITE/CLOSE/DUP 等系统调用及磁盘 EXEC 不属于 BC-03，仍是后续工作。
