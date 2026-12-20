# 第四阶段联合验收单

2026-12-18。以契约 V1 §§1–4、13–20 和分工 V2 D8–11 为准。执行前由三方确认同一提交、配置、镜像及下列依赖，保留 clean build 日志和 SHA256。禁用自动格式化、自动重试及在原盘上运行。

|用例|A 提供|B 提供|C 提供|输入和验收判据|当前证据|
|---|---|---|---|---|---|
|INT01|平台、链接、版本|启动与超时|挂载与格式|单 hart RV64、128 MiB、OpenSBI、同一提交三方干净启动|各自目标有证据，联合 BLOCKED|
|INT02/03|跨页校验、深复制|指针检查、fork/wait|偏移及文件|第二页非法返回 EFAULT 且偏移不动；父子写同 VA 隔离，回收后页数恢复|B 用户态运行见 guest，真实 FD BLOCKED|
|INT04/10|timer、页|RR、快照、Pipe 条件锁|包装联测|两个计算任务均推进，sleep 让出，空读满写可唤醒，最终关闭 EOF/EPIPE|B 独立 PASS，包装待联|
|INT05/06|内存快照|独立 FD 表、dup、fork、退出回收|引用、共享偏移|两次 open 独立，dup/fork 交替读连续；循环后等待、关闭、缓存稳定再比页、file、inode|Host 注入通过，联合 BLOCKED|
|INT07/11|用户空间与 ELF 映射|复制 path/argv、原子替换|exec 忙引用|坏 ELF、超长 argv、读失败旧程序不变；打开和加载期间 unlink 返回 EBUSY，关闭后可删|联合 BLOCKED|
|INT08/09|UART、virtio|/bin/init、sh、wc、重启|初盘、文件后端|跨块内容关机重启一致；echo hello > a，cat < a，cat a 送 wc 得 1 1 6，子进程均回收|Host 组合和 UART 分测通过，联合 BLOCKED|
|INT12/13|检查器|FD 耗尽、批测|inode/磁盘/日志满、undo|EMFILE、ENOSPC、ELOGFULL 逐一核对，下一次成功写无残留，fsck 结构内容均过|联合 BLOCKED|
|INT14/15|真实写、屏障、fsck|下方六场景与外部预期|两策略、事务复用|逐写切点，commit 之前旧整体状态，之后已提交整体状态；no-log 记录真实反例或无反例|BLOCKED|
|INT16|恢复启动输出|从各 cut 盘重建所有恢复前缀|恢复专用路径、重放、清零|每次第二恢复与第一次终盘 SHA 相同，结构和语义均过|BLOCKED|
|INT17/19|块快照|损坏轨迹与 cmp|所有写走统一驱动|丢行、重复、CRC 错、截断拒绝；k=N 与正常终盘逐字节同|裸块 PASS，V1 BLOCKED|
|INT18|F01–F12|消费报告|黄金盘与坏盘|位图、目录、重占、泄漏、错长度、损坏日志均定位，镜像不变|本轮初态语义通过，完整坏盘集 NOT_VERIFIED|
|INT20|失败和 DMA 安全|保留失败、分母|停止服务或恢复要求|提交写或 fence 失败后不普通 abort，不继续清日志；不确定单列|BLOCKED|

## 输入与判定

- synthetic：tests/test_crash*.py 校验事件、边界和输入损坏。测试字节不承担磁盘格式正确性证明。
- Host：tests/b4_flow.py 替换启动函数，调用真实 A4 fsck。3 个父样本、9 个恢复前缀，0 次真实启动。tests/test_foreground.py 用 Linux 进程与文件，统计命令使用固定格式样本。
- RV64：本轮 B 调度和工作负载错误启动，A4 disk_version=0 裸块，J 的独立 MODE=fs 同次启动 replay。三个不同目标均不满足恢复专用重启验收。
- 正式：同一 kernel SHA、同一干净初盘。create 先创建空文件再写 aaa；overwrite 重开写 new；append 在 511 字节后写 bc；mkdir 建目录；unlink 关闭后删；reuse 建文件、写 aaa 再追加 20 次 x。只接受场景定义的整体状态，含空文件和已提交短前缀。C 确认每步一事务后使用；分片变化先更新场景与 oracle。
- 运行边界：默认 model-ordered-512，单写者 raw、cache=writethrough。每次 BOOT 带新 ID，写完成才计数，TRACE_END 后等 QEMU 完全退出。单启动 30 秒、样本 120 秒，超时保留原始结果。写失败不作纯前缀证明。该模型不覆盖撕裂、重排和真实掉电。

## 联合执行入口（待满足条件，未执行）

在仓库根目录设置 BASE 为 C 初盘，KERNEL 为具备五项 fw_cfg 与完整事件的联合内核，FSCK 指向 A 的 main.py。另选不存在的目录 RUN。保留运行目录和所有输入，二次驱动还会访问记录的绝对路径。

```bash
set -eu
: "${BASE:?}" "${KERNEL:?}" "${FSCK:?}" "${RUN:?}"
mkdir "$RUN"
sha256sum "$BASE" "$KERNEL" "$FSCK" >"$RUN/inputs.sha256"
python3 -B tools/crash/scenarios.py --base "$BASE" --out "$RUN/spec"
suite=0
python3 -B tools/crash/suite.py --spec "$RUN/spec" --base "$BASE" --kernel "$KERNEL" --fsck "$FSCK" --out "$RUN/data" || suite=$?
report=0
python3 -B tools/crash/report.py --input "$RUN/data" --output "$RUN/report" || report=$?
sha256sum -c "$RUN/inputs.sha256"
printf 'suite=%s report=%s\n' "$suite" "$report"
test "$suite" = 0 && test "$report" = 0
```

suite 依次执行 capture、rebuild、run 和 log 的 recovery_again。no-log 的实际反例会令整套命令非零，保留并人工逐组解释。每场景 N 次成功写要求 N+1 个父样本。对参与的每个父盘 I，恢复写 R 次，须从 I 生成 R+1 个二次前缀。比对 plan、manifest、second.json、cases.csv、comparison.csv、summary.json，单列未参与、超时与 IO_UNCERTAIN。任何未启动、证据缺失、fixture、检查器未执行语义、仍需恢复均不能计作真实 PASS。log 全覆盖且独立结构与语义通过才签收。复验前不删除镜像或重用输出目录。
