# B 第三阶段 C 第九次交付联合回归

C 固定版本为 dev-C-p3-console @ 89c56483d1db38b0357ae68229cceaaa51e1287e。
B 消费端为 dev-B-phase3 @ a85912ea27662dd66605358a2a9234ea2e1ba1d1，代码提交为 485f8023ffb2ce32e223998ddaaea1ca40a15105。

本目录保存专项测试补丁、复现脚本和来源哈希清单。原始串口、构建日志、镜像和详细输出独立保存于 Ubuntu 共享目录 /mnt/hgfs/vmwareshare/LitheOS-B-C-phase3-integration/build/B_P3_C9_FSSTAT/，其 SHA256SUMS 可核对文件完整性。

## 复现

准备 C 固定版本的全新导出副本，在该目录运行 B 仓库中的脚本绝对路径。脚本引用 B 第十六次归档的联合补丁，应用本轮专项测试，创建一次性内核和镜像，运行四组 QEMU 用例。

    bash /path/to/B-repo/docs/phase3/B_P3_C9/reproduce.sh

依赖 RISC-V GCC、QEMU virt/OpenSBI、Python 3、Make 和 Git。实际执行环境为 GCC 10.2.0、QEMU 6.2.0、RV64 virt 单 hart、128 MiB。

## 已验证内容

| 用例 | 实际观察 |
|---|---|
| 普通内核、真实用户态并发写入 | 父子进程各写入 8 次 513 字节，各文件 4104 字节，Wait、长度和逐字节读回通过，设备计数 11 → 205 |
| 设备计数一致性专项 | 在测试包装器中记录 C 实际取得的设备计数，并逐进程与 fs_stats 输出比较，通过 |
| 统计失败专项 | 注入真实位图读取失败，C 快照逐字节清零。用户 fsstat 返回 -EIO，预填缓冲区保持，撤销故障后恢复，通过 |
| 64 位值传递专项 | 测试注入 2^40 增量，真实用户态收到 1099511627787 → 1099511627981，通过 |
| Host | B fsstat 定向测试退出 0，联合 Host 66 项 OK |

普通内核未启用测试包装器。高位计数专项通过链接包装器注入数值，验证真实系统调用 ABI。设备实际写请求使用普通内核验证。C 的驱动、块接口头文件及 fs.c 均与固定提交逐字节一致，manifest.json 记录来源及构建哈希。

C9-tests.patch 仅包含 tests/p3_c9_counter.c、tests/p3_c9_guest.c、tools/p3_c9_regression.py 和显式 C9_CASE 构建开关。测试包装器只在专项构建启用。生产配置继续使用 C 的设备计数实现。

A 的 trace 开关、事件游标和设备失败路径复核待 A 反馈。ABC 最终冻结与完整六场景崩溃矩阵另行验收。
