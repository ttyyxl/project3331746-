# H2第二阶段AB联合开发第5次上传过程记录

## 版本与上传结果

- 分支：H2；远程：GitHub origin。
- 上一固定版本：60e2435a763f98f1e863c6f6040e2740ea3d047e（H2X4）。
- 本次功能提交：4c6f980b58a323e5f2c10637b6e2b8bc545f8977。
- 提交说明：feat: integrate paged normal boot with timer-driven scheduler idle。
- Ubuntu终端确认普通推送成功，HEAD与origin/H2一致。
- 功能提交统计：52 files changed, 1620 insertions(+), 4 deletions(-)。

## 功能集成

normal模式接入内核Trap、Sv39分页、B进程表、定时器及调度器，空就绪队列进入Idle等待。
补齐VirtIO MMIO映射与DMA地址校验；单核轮询传输期间关闭SIE，允许STIE保持启用，并恢复调用前的SIE状态。
内核时钟路径由A重新设置定时器，再调用proc_tick(false)。此前用户态回调约定保持不变，避免重复计时与抢占。
正式normal构建未启用H2_BOOT_VERIFY及固定扇区CRC探针。

## Ubuntu RV64/QEMU验收

1. 隔离启动4组：normal-bare、normal-disk、probe-bare、probe-disk全部通过。
2. 探针验证分页及定时器启用后的磁盘读取、扇区CRC、SIE恢复、STIE保留及连续8次时钟处理。
3. 原有11组专项回归通过：context、context-paging、h2-irq、h2-irq-paging、h2-irq-fault、h2-idle、h2-idle-paging、h2-user、h2-fork、h2-fork-fault、aspace。
4. h2-irq-fault出现预期非法指令内核异常与PANIC；h2-fork-fault验证用户异常退出状态258及页面回收。
5. 应用补丁后重新编译normal，在正式工作区完成有盘与无盘2组启动确认。
6. QEMU退出码124仅表示限时结束；验收依据为串口标记。最初11份空日志未纳入验收，随后采用显式串口文件重新采集。
7. 磁盘测试使用Modern模式参数-global virtio-mmio.force-legacy=false和-snapshot，基础镜像检查前后哈希一致。

## 联合证据

- docs/evidence/H2_BOOT_IDLE/：36个文件，包含启动、回归、编译、补丁、摘要及哈希清单。
- docs/evidence/H2_B_INDEPENDENT/：5个文件。B独立复核对应73f459bbde7fd18a81a208a81cefb04ffbca4efc；材料为实际终端输出整理记录，并非原始串口捕获。
- docs/evidence/H2_AC_MKFS_FSCK/：4个文件。C mkfs版本37c7c800cc7dca6a82ac027bca1b002af1e82b73，A4检查器版本cf309c6ab4f5bfb1660c2645d1c89db3cd97e828；新一轮复验STRUCTURAL_OK，退出码0。此前空证据未使用。
- 共45份证据；源码及暂存证据SHA256核对通过，git diff --cached --check通过。
- 基础镜像SHA256：909612ebc901c15cd708053e1c09358114ad98b9dc181c8d4751baf70bac332b。
- 启动证据manifest SHA256：98bff63accab0757d576197310829bc02e1d8601c90c615b886e57332546b745。
- 交接文档：docs/handoff/H2_BOOT_IDLE.md。

## 当前范围与后续事项

本轮面向固定QEMU virt平台、128 MiB内存、单核RV64环境。
normal尚无首个用户进程，分页初始化仍复用kernel_paging_selftest()。
本轮未验收文件系统写入、storage_fence、非空FD/cwd继承与回收或F12文件语义。
C最新文件系统分支及B文件资源接入另行联合验收，未合并进入本次功能提交。
include/kernel/asm_offsets.h及tools/__pycache__/为本地生成文件，未纳入提交。
本记录在功能提交上传成功后整理，作为独立H2X5文档提交。
