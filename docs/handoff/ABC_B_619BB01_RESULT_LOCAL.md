# ABC 固定集成版本 B 验收结果

本报告原为本地待确认结果。用户随后授权将本轮测试与证据归档至 B 自有 dev-B-phase4 分支，过程见第十二次上传记录。未向集成分支提交本轮改动。受测分支为 integration/abc-final-review，精确生产源码提交为 `619bb0163880f13ef3c728e89577c6a8e48fea77`。工作树使用本地分支 b/abc-final-619bb01，HEAD 保持该提交。

## 1. 验收结论

B 正常集成配置的验收完成。Host 93/93，13 次成功非矩阵启动通过，日志恢复 262/262、二次恢复 637/637，无日志 61/83 通过并保留 22 个结构错误。全局 trace-off 启动配置未通过，独立块驱动关闭 trace 插桩的用户态验证通过。

B 用户态和成功写前缀矩阵已在指定集成源码上执行。完整构建参数中 B_TRACE_REV 为实际集成 SHA，正常 Shell、Workload 及测试内核的哈希见[来源清单](../evidence/ABC_B_FINAL_619BB01/provenance.json)。没有覆盖 A/C 生产源码，没有把其他 B 分支生产文件覆盖到此集成树。

**全局关闭 CONFIG_BLOCK_TRACE 的配置尚未通过启动。** 固定源码中 mm/kvm.c 只在该宏开启时映射 fw_cfg 页，B_A_P4 仍会读取 fw_cfg，触发地址 0x10100008 的存储缺页。保留原始失败，建议集成负责人确认是否支持此配置。仅对块驱动关闭 trace 插桩、保留原始启动映射的专项已经通过，两项结论分别记录。

收尾时发现远端已独立推进至 3ac4ee37349030caa4ef59053af996f6cae04419，其父提交 0b567443d8b0653af6d014c8cc300304a6f3f817 已合入 B 统一版本 17ddf578dd2ff03064e4fd96e1ae6c6c1341d22d。祖先关系核对通过，生产文件与本轮基线存在差异。本报告没有对该新版本运行矩阵，不能据本次结果宣布远端最新版本通过。

本次不是 ABC 总体签收。块锁、完整 trace 关闭配置及 A 独立 fsck/轨迹交叉验收继续由 A 负责；C 保持提供方冻结，发生提供方缺陷时另建修复提交。

## 2. 固定版本与来源

|项目|版本|
|---|---|
|实际受测集成 SHA|619bb0163880f13ef3c728e89577c6a8e48fea77|
|集成 A 来源|01bb436c7055b61eebea79532c29932b9ab7a5df|
|集成 B 起点|387bded94a681ddaf5fb3ecb75c7fe6d95341391|
|集成 C 来源|89c56483d1db38b0357ae68229cceaaa51e1287e|
|额外专项测试来源|B 的 70b297c914abda757378af7f411484904224fc23 中 6 个 tests/b410 文件，逐文件哈希保留|

37 项模块来源哈希和原烟测 manifest 中 104 项文件哈希均复核通过。重新构建后再次核对 Makefile、arch、drivers、include、kernel、mm、user 共 108 个生产文件，与实际集成提交逐字节相同。源码身份、正常内核身份与测试注入配置可据清单复查。

该固定集成源码以 B 387bded 为起点，尚不包含 B 后续统一版本。本次按 A 指令对 619bb01 验收。队友在本轮收尾时已将远端更新为包含统一版本的 3ac4ee3，后续应共同确认新基线并安排受影响的回归。

## 3. 实际环境与复现命令

Ubuntu 22.04.5 LTS、Python 3.10.12、GCC 11.4.0、RISC-V GCC 10.2.0、QEMU 6.2.0、OpenSBI v0.9。RV64 virt、单 hart、128 MiB、16 MiB V1 磁盘，model-ordered-512，writethrough。使用已有工具链，无需 -misa-spec=2.2 即可编译，无提供方源码改动。

在集成工作树执行以下入口，输出目录必须是新目录。本次输出为 /tmp/abc-b-run 和 /tmp/abc-b-traceoff-verified。独立工作树的 Git safe.directory 仅通过进程配置指定该路径，没有修改全局信任配置。

```bash
python3 -B tests/abc_b_final.py --out /tmp/abc-b-run
python3 -B tests/abc_b_traceoff.py --build /tmp/abc-b-run --out /tmp/abc-b-traceoff-verified
python3 -B -m unittest discover -s tests -p 'test_*.py' -v
python3 -B tools/crash/report.py --input /tmp/abc-b-run/matrix --output /tmp/abc-b-run/report
```

实际首次总入口在专项测试自复制时出现 SameFileError，Shell 和门禁已经通过。入口修正为从独立测试目录执行，专项改用 special-final 新目录。之后从专项继续执行完整矩阵。复现入口已使用修正后的调用和目录名称，失败记录保留。

正式矩阵通过的实际命令如下。

```bash
out=/tmp/abc-b-run
python3 -B tests/b410_check.py --build "$out" --out "$out/special-final"
python3 -B tests/b49_suite.py --base "$out/base.img" --kernel "$out/tree/build/phase3-v1-workload-runtime-a-p4/kernel.elf" --fsck "$out/tree/tools/fsck/main.py" --out "$out/matrix" --jobs 3
```

[完整构建命令](../evidence/ABC_B_FINAL_619BB01/build/)及各测试目录的 command.json、QMP 和退出码均归档。每个正常内核都以 B_TRACE_REV=619bb0163880f13ef3c728e89577c6a8e48fea77 编译；矩阵每次 BOOT 事件均检查该值，且记录 kernel_sha256，不沿用烟测的 387bded 标签。

## 4. 用户态、计数及错误路径结果

|项目|实测与判定|
|---|---|
|Host|93/93 通过，原负面 fixture 的 ENV_ERROR 为预期测试数据。总结果 OK，没有 skipped。|
|Shell 双启动|相对路径、重定向、管道、getdents、stat、磁盘 Exec、共享偏移、FD 耗尽、132 次开关与 12 次进程回收通过。69,632 字节文件重启逐字节读回通过。|
|恢复门禁|干净盘、提交盘双策略、损坏 payload 双策略共 5 次恢复启动通过。成功恢复结束后不发布 INIT；损坏日志返回负错误码且零写入、磁盘不变。|
|fsstat 正常链路|磁盘用户程序真实调用 syscall。正常 C 快照等于 A 设备计数，0→16，逻辑写入 14 字节。|
|真实统计失败|通过 C 的 buf_read_fail_block=52 触发实际位图读取失败，C 80 字节快照逐字节为零。B 返回 -EIO，不改用户输出缓冲。撤销故障后继续正常统计。|
|无效版本与长度|测试专用链接包装器分别注入，B 均返回 -EIO 且用户缓冲不变。|
|64 位传递|测试包装器注入 2^40+3，用户态收到 1099511627779，未截断。该值是定向注入，不代表真实执行万亿次设备写。|
|copyout 错误|真实用户地址 0 返回 -EFAULT，随后有效调用正常，计数不变。|
|块驱动 trace 插桩关闭|仅原始 drivers/virtio_blk.c 使用 -UCONFIG_BLOCK_TRACE 编译，其他启动配置不变。用户专项 8 次快照及失败处理通过，计数 0→16，没有 WRITE_OK 事件。完整命令和对象哈希保留。|
|12,584 字节 ELF|样本包含真实 RX 和 RW 的两个 PT_LOAD，文件末端 296 字节位于磁盘间接块，入口检查全部内容及 BSS 清零。两次独立启动均经磁盘 Exec 成功，ELF SHA256 为 40343dbf3ba30683a1aba95a7227d0bb532752737fa0389e02f722f5b8c2f2fa。|
|共享 FD 容量竞争|偏移 65536 时两个 fork 子进程各请求 4096 字节。恰有一个完整成功、一个 -EFBIG，最终大小 69632，末段仅含成功方完整内容。满文件再写 2049 返回 -EFBIG，设备计数及逻辑字节不增加。dirent size=40、align=4、reserved 清零断言通过。|
|独立 fsck|正常 Shell、统计错误、ELF、容量竞争及 driver trace-off 盘结构检查均通过。Shell 的内容由用户探针和 Host 单独读盘核对，未将纯结构 fsck 标为语义通过。|

成功的非矩阵 QEMU 启动共 13 次，均检查退出码 0、预期输出和 QMP 退出原因。失败配置启动另列第 6 节，不计为通过。

fsstat 故障和大值只在单独链接的测试内核中注入，正常 Shell 和矩阵内核没有包装器。测试修改了链接配置和测试源，不改提供方生产文件。

|场景|日志通过 / 总数|无日志通过 / 总数|结构错误|二次恢复一致 / 前缀数|
|---|---:|---:|---:|---:|
|mkdir|12/12|2/5|3|37/37|
|create|17/17|3/6|3|42/42|
|append|28/28|5/10|5|78/78|
|overwrite|22/22|4/7|3|51/51|
|unlink|26/26|4/9|5|67/67|
|reuse|157/157|43/46|3|362/362|
|合计|262/262|61/83|22|637/637|

全部 982 次恢复编号互异，QEMU 正常退出。262 个日志切点全部参与 637 个二次恢复前缀，终盘与各自父结果一致。fsck 对无日志结构错误返回 1，其余样本返回 0。没有超时、无效轨迹、环境错误、I/O 不确定或缺失样本。所有实际 BOOT 事件均标记集成 SHA 619bb0163880f13ef3c728e89577c6a8e48fea77。

suite.py 与 report.py 因真实无日志反例退出 1，b49_suite.py 核对分母、合法对照判定和退出码一致后退出 0。没有排除任何失败样本。设备统计为各启动内的独立计数，成本表按各自采集区间计算，不用跨启动 fsstat 差值。

日志采集共 34 笔事务、256 次成功块写，无日志 77 次成功块写，两者各包含 548 字节逻辑文件写入。mkdir 分母为零，写放大留空。

## 5. 镜像、证据与来源完整性

矩阵保留每个输入盘、恢复盘和全部切点，不清理失败盘。Shell 和门禁原脚本删除的临时盘，已从完整基准盘及原始成功写事件重建，逐盘验证输入 manifest 哈希及预期终盘。Shell 终盘哈希与原始 fsck 报告一致。重建镜像及逐盘哈希均在完整归档的 retained/ 中。

[来源与内核哈希](../evidence/ABC_B_FINAL_619BB01/provenance.json) · [专项](../evidence/ABC_B_FINAL_619BB01/special/summary.json) · [driver trace-off](../evidence/ABC_B_FINAL_619BB01/traceoff-driver/summary.json) · [矩阵](../evidence/ABC_B_FINAL_619BB01/matrix-summary.json) · [逐例明细](../evidence/ABC_B_FINAL_619BB01/report/cases.csv) · [静态报告](../evidence/ABC_B_FINAL_619BB01/report/comparison.html) · [写入成本](../evidence/ABC_B_FINAL_619BB01/metrics.csv)

代表无日志 mkdir cut-1 反例保留在 counterexample/。输入盘与恢复盘逐字节相同，inode 2 引用了位图仍标空闲的块 61，fsck 报 F05，退出 1。压缩镜像和解压后 SHA256 可实际获取。

本地完整归档为 `ABC-B-619bb01-evidence.tar.gz`，包含受测源码、内核、原始命令、正常及失败配置、全部矩阵镜像和日志。SHA256 为 `05dc34db272c63ab95437ea25a69c9d470a100a3ddd10c2e6ee29a0ccf07b76d`。此文件尚未外发，待用户与队友确认。

## 6. 问题、处理及剩余事项

1. 首次专项入口将测试文件复制到自身，SameFileError。改为从独立工作树执行专项入口，在新目录完整重跑成功。
2. 全局 -UCONFIG_BLOCK_TRACE 后启动访问 fw_cfg 触发 KERNEL TRAP。定位至 drivers/boot_config.c 的 select_item，地址 0x10100008，集成 mm/kvm.c 的 MMIO 映射受 CONFIG_BLOCK_TRACE 保护。没有擅自修复冻结源码。该配置未通过，需要集成负责人决定正式支持方式及新固定提交。
3. 驱动单独关闭插桩的首次诊断复用了已有 kernel 路径，Make 未重新链接，保留了旧失败。改为新 BUILD 路径后发现新增对象未成为既有 kernel 规则的前置依赖，补充显式依赖后构建并运行通过。均为测试构建文件调整，原始失败保留。
4. 受测 619bb01 尚未包含 B 统一提交。远端新版本 3ac4ee3 已包含，该版本本轮尚未验证，需队友共同确认下一轮固定基线。
5. A 的独立计数/trace/块锁/fsck 复核、C 的提供方签收与 ABC 最终确认仍待汇总。当前不宣布 ABC 总体验收通过。

模型限定单 hart、model-ordered-512、有序成功块写前缀与一次恢复中再次中断。未宣称物理 FLUSH、多 hart 或无限次故障正确性。失败及完成不确定的写不进入纯成功前缀证明。

## 7. 本地待确认状态

测试结束时没有创建提交或推送，也没有向队友发送消息。随后用户授权在 B 自有第四阶段分支归档，实际上传状态见第十二次过程记录及回执。本地受测 HEAD 仍是用户指定的 619bb01，远端由队友独立更新至 3ac4ee3。B 开发分支保持原状。新增测试、报告、证据和补丁包保留在独立本地工作树，待用户明确确认后再决定是否提交到 integration/abc-final-review。
