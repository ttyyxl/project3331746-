# Git 基线与变更范围

开发分支 dev-B-phase2，HEAD 836273e736ba884cf731c1de8dcde6d8aa80ab72。父提交 15a156a 和 c4129ed，祖先关系已核验。工作区起始时无已跟踪差异，暂存区为空，有 5 个历史 pace_test.c 开头的未跟踪文件。相对本地 origin/dev-B-phase2 领先 26、落后 0，未 fetch。backup/dev-B-phase2-before-main-20261213 保留在 15a156a。

stash@{0} 为 699999ed9195a104abace03650f1fe8034de75c5，父提交 15a156a / 58d84cf / 6ad74ba。含未跟踪项共 76 文件，+9656/-256。已比较 15 个跟踪路径，第三父提交含 61 项。仅 tests/test_boot_runner.py 与 main 同路径改动，保留 main 两个分段 panic 测试并合入 A2 参数。保留原独立 A3 检查器。Windows 模拟进程使用确定的 LF 字节，taskkill 失败后立即终止本次子进程，未放宽超时或匹配断言。

已阅读 B2-P2-06A-07A-08A-implementation-20261213.patch 与 B2-P2-06A-07A-08A-workspace.patch 的 diff 路径及实现片段。前者包含交接文档，后者包含 proc.h 差异。以 stash 实际源码与合并基线逐文件比对，未整包应用。旧补丁、Manifest、验收记录及重复入口保留在原 stash。

## 已跟踪变更

- include/kernel/proc.h
- kernel/proc.c
- kernel/proc_internal.h
- kernel/syscall.c
- tests/Makefile
- tests/boot_b_v01.json
- tests/host_include/kernel/mm.h
- tests/kernel_selftest.c
- tests/proc_kstack_host_support.c
- tests/run_b_target_cases.py
- tests/run_proc_kstack_tests.py
- tests/runner.py
- tests/syscall_host_selftest.c
- tests/test_boot_runner.py
- tools/b_acceptance.py

进程头和实现负责时间片、Idle、Fork、Wait；syscall.c 接入正式分发。测试 Makefile 和启动批处理选择 A2 架构文件，处理 main 精简 arch.h 的头文件优先级，保留当前 B 进程头。其余测试支持文件用于边界注入、分发、串口及运行器校验。tools/b_acceptance.py 执行分组、分配新目录并记录源码哈希。

## 新增测试与支持文件

- tests/check_a2_dependency.py
- tests/host_include/kernel/uaccess.h
- tests/proc_fork_wait_host_selftest.c
- tests/proc_idle_host_selftest.c
- tests/proc_lifecycle_target_stubs.c
- tests/proc_phase2_rv64.c
- tests/proc_timer_idle_rv64_selftest.c
- tests/proc_timeslice_host_selftest.c
- tests/run_phase2_life.py
- tests/run_proc_timer_idle_rv64.py
- tests/test_proc_fork_wait_host.py
- tests/test_proc_idle_host.py
- tests/test_proc_timeslice_host.py

新增 docs/phase2/ 下实现报告、验收指南、A 交接、C 依赖和本文。git diff --stat 仅统计已跟踪差异，新增文件需单独查看。git diff --check 无错误；git diff --cached --stat 为空。Windows Git 可能提示 LF/CRLF 转换。未改 A/C 生产文件，无提交、推送、切换、清理或 stash 应用操作。提交前只选择上述 B 路径及五份文档，排除已有五个异常文件和 build。

## 跨模块补充变更

在既有差异基础上追加 include/kernel/proc.h、kernel/proc.c 的用户定时回调与首次返回校验；扩展时间片、Fork/Wait 和 RV64 生命周期用例。新增 tests/phase2_linux_context.c、tests/test_phase2_linux_context.py 以及依赖闭环报告和 A/C 接口请求，更新验收、实现与交接说明。原始未跟踪文件与 stash 保留。
