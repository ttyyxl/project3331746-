# LitheOS

<!-- LITHEOS-CONTEST-TOPIC:START -->
## 参赛项目与选题

- **项目名称**：LitheOS
- **作品完整名称**：LitheOS：基于 RISC-V 的轻量级操作系统内核设计与崩溃恢复机制研究
- **参赛赛道**：OS 原理赛道
- **选题方向**：内核实现方向

### 题目内容

本项目面向 RISC-V 64 位架构，在 QEMU virt 平台实现轻量级操作系统内核，
涵盖启动与异常中断、物理与虚拟内存管理、进程调度、系统调用、
文件描述符与管道、用户态程序与 Shell、块设备驱动、文件系统与缓存等功能。

在基础内核之上，重点实现文件系统块级重做日志与崩溃恢复，
关联用户操作、文件系统事务及设备成功写入事件，
通过成功块写前缀枚举、恢复过程再次中断验证和独立文件系统检查，
核对固定实验模型下的恢复正确性及日志写入成本。

实验范围限定于 RV64 单 hart、model-ordered-512 有序成功块写模型；
不将结果外推为真实硬件 FLUSH、撕裂写或任意持久化乱序保证。
具体实现、实验版本、结果及限制见项目设计报告和证据索引。

<!-- LITHEOS-CONTEST-TOPIC:END -->

## 许可证

团队原创源代码、构建与测试脚本采用 [MIT License](LICENSE)；团队原创文档及示意图采用 [CC BY-SA 4.0](LICENSE-DOCS.md)。第三方内容保留原许可，来源、依赖和核查边界见 [第三方说明](THIRD_PARTY_NOTICES.md)。

LitheOS 是面向 RISC-V 64 的教学内核。在 QEMU virt 单 hart 上，用户可以通过串口 Shell 运行磁盘程序，用管道连接命令，并在重启后检查文件内容。存储实验通过截断成功写入序列，比较启用和关闭日志时的文件系统状态。

**[构建与双启动演示](docs/integration/experiments/README.md)** · [文档导航](docs/README.md) · [接口与磁盘格式](docs/contracts/README.md) · [联合签收](docs/integration/reviews/ABC_FINAL_SIGNOFF.md)

## 从一条命令看内核

```text
串口输入 → Shell 解析 → 进程、系统调用与文件描述符（B）
                            ├─ 管道端点（C）↔ 管道核心（B）
                            └─ 文件对象、目录与 inode（C）
                                 ↓ 缓存与 Journal（C）
                            VirtIO 块驱动、屏障与轨迹（A）
                                 ↓
                            V1 镜像 → 独立 fsck（A）
```

[成员 A](docs/members/A/README.md)提供中断、内存、调度和块设备支持。[成员 B](docs/members/B/README.md)实现进程和用户态调用，并驱动故障实验。[成员 C](docs/members/C/README.md)负责文件系统、事务与恢复。三方在[联合交接表](docs/integration/README.md)中列出接口边界与对应验证。

## 如何验证

安装 RISC-V 裸机 GCC、QEMU virt 与 OpenSBI、Python 3、GNU Make 和 Bash，在源码根目录执行下列命令。只需当前源码树，支持仅克隆 main 或解压源码包。

```bash
bash tools/verify_main.sh
```

[复现步骤](docs/integration/experiments/README.md)包含所需工具和故障定位。第一次启动在目录中创建文件并运行管道，第二次从同一镜像读回文件。成功时测试程序报告两次退出码均为 0。

历史断电实验采用 `model-ordered-512`。日志首次恢复通过 262/262，恢复途中再次中断通过 637/637。无日志对照通过 61/83，保留 22 个结构失败反例。模型不保证硬件 FLUSH。详见[独立审计](docs/evidence/ABC/A_ABC_FINAL_AUDIT/B411_INDEPENDENT_AUDIT/A独立审计结论.md)。

早期 P3-02 用户态探针仍可用 `make MODE=phase3 run` 运行。其验收行是 `P3-02: init exit status=7; user syscall probe PASS`，覆盖范围仅限该历史模式。

## 项目设计报告

- [PDF阅读版](LitheOS_项目设计报告.pdf)
- [Word可编辑版](LitheOS_项目设计报告.docx)

## 历史过程材料

[阶段过程文档与开发历史](LitheOS_阶段过程文档与开发历史/打包说明.md)，为 cbf9110 阶段快照；原始 ZIP 同时保留在 docs/archives/。
