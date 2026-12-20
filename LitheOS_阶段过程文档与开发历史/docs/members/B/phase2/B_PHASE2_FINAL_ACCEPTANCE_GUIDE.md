# Ubuntu 22.04.5 手动验收指南

## 一次执行 B 全部独立检查

在共享目录执行。使用 QEMU 6.2、riscv64-unknown-elf-gcc 10.2、Make 4.3、Python 3.10。默认 A2 快照 build/a2-17058f0 已在当前共享目录核对。脚本不会切换 Git 分支。以下命令使用独立子 shell，失败不会关闭当前终端。

```bash
(
set -eu
cd /mnt/hgfs/vmwareshare/project3331746-
git status -sb
git merge-base --is-ancestor 836273e HEAD
test "$(git branch --show-current)" = dev-B-phase2
for x in python3 cc make riscv64-unknown-elf-gcc riscv64-unknown-elf-ld riscv64-unknown-elf-readelf riscv64-unknown-elf-objdump riscv64-unknown-elf-nm qemu-system-riscv64
do
  command -v "$x"
done
python3 -B tools/b_acceptance.py --target
)
```

不指定 --out 时从 build/b-phase2-final-acceptance-20261213-01 依次寻找新编号，已存在的目录不会复用。以控制台 EVIDENCE= 行为准。若需要单独执行 Host，使用 python3 -B tools/b_acceptance.py，不加 --target；仅 Host 时 target_status 为 NOT_RUN，overall_status 为 INCOMPLETE。完整入口已经包含 Host，无须重复执行。

## 顺序、预期和定位

| 步骤 | 通过条件 | 在本轮目录内查看 |
|---|---|---|
| Host discover | 当前 34 个测试，OK，无跳过 | host-python-tests.log |
| Host 栈 | Case 0–3 PASS，后三项精确匹配预期 panic | kstack-host-tests.log、kstack-host/case*-run.log |
| A2 源码 | A2_DEPENDENCY_CHECK PASS | check-a2-snapshot.log |
| RV64 栈 | 四个场景与预期输出及 ELF 检查一致 | kstack-rv64/case*-build.log、case*-run.log |
| RV64 B 回归 | Case 0、6–10 BOOT_OK，1–5 为指定 PANIC，全部 passed 为 true | target-results/summary.json、case-N/build.log、case-N/serial.log |
| Idle | B_P2_05B_REPEAT: OK、B_P2_05B_LAST_EXIT: OK、B_P2_05B_TIMER_IDLE: PASS | p2-05b-timer-idle/build.log、serial.log、summary.json |
| S 态生命周期 | B_RV64_SLICE_POLICY: OK、B_RV64_REAL_MM_WAIT: OK、B_PHASE2_LIFECYCLE: PASS | phase2-life/build.log、symbols.log、life.map、serial.log、summary.json |
| 用户 ELF | check、inspect、embed 均返回 0 | user-elf-check-inspect-embed.log、user-build/ |

Case 1–5 分别验证递归加锁、未持有锁、调度器未启动的退出、临界区开中断、持锁开中断后解锁。测试框架的模拟 ENV_ERROR 行属于启动器负例，判断依据为 unittest 结尾和本轮 JSON。失败后其余组 NOT_RUN。A2 目录缺失需恢复指定快照，哈希不符不能直接改期望值。

## 各组单独复查命令

仅排障时使用，以下命令一次生成全新的独立排障目录。完整汇总使用上方统一入口。各组所需的实际 argv 也在统一入口 summary.json 的 results 中。

```bash
(
set -eu
cd /mnt/hgfs/vmwareshare/project3331746-
mkdir -p build
D=$(mktemp -d build/b-phase2-diagnose-XXXXXXXX)
echo "$D"
A=build/a2-17058f0
python3 -B -m unittest discover -s tests -p 'test_*.py' -v
python3 -B tests/run_proc_kstack_tests.py --mode host --out "$D/kstack-host"
python3 -B tests/check_a2_dependency.py --a2-root "$A"
python3 -B tests/run_proc_kstack_tests.py --mode rv64 --a2-root "$A" --out "$D/kstack-rv64"
python3 -B tests/run_b_target_cases.py --a2-root "$A" --out "$D/target-results" --build-out "$D/target-build"
python3 -B tests/run_proc_timer_idle_rv64.py --a2-root "$A" --out "$D/idle" --build-out "$D/idle-build"
python3 -B tests/run_phase2_life.py --a2-root "$A" --out "$D/phase2-life"
make -C user check inspect embed OUT="../$D/user-build"
)
```

## 最终汇总

下列命令选编号最大的目录。并行或多次运行时应与 EVIDENCE 核对。缺少 summary.json 表示尚未形成结果，不能回退引用旧 PASS。

```bash
cd /mnt/hgfs/vmwareshare/project3331746-
D=$(ls -d build/b-phase2-final-acceptance-20261213-*/ | sort -V | tail -1)
echo "$D"
python3 -B -m json.tool "${D}summary.json"
```

仅 B 独立范围要求 host_status、target_status、overall_status 全部 PASS。核对 environment.json、sources.json、各组日志与 serial.log。Idle 使用 A2 硬件时钟和测试地址空间。phase2-life 使用 main 的真实页分配、页表、as_clone、copyin/out、调度与系统调用，以链接器包装首次用户返回，注入用户 Tick，执行 NPROC+2 轮回收。这两组都不能替代真实 U 态抢占。production_user_trap、hardware_user_preemption、user_fork_return 保持 BLOCKED_BY_A，FD_cwd 为 DEPENDENT_ON_C。不要运行此前 A 的六组脚本。

## 跨模块专项补充

完整命令 python3 -B tools/b_acceptance.py --target 已包含新增用例。只诊断本轮 Host 时可执行下方命令，无需在全量验收前重复运行。

```bash
cd /mnt/hgfs/vmwareshare/project3331746-
python3 -B -m unittest discover -s tests -p 'test_proc_timeslice_host.py' -v
python3 -B -m unittest discover -s tests -p 'test_phase2_linux_context.py' -v
```

预期第一组 2 项 OK，第二组 1 项 OK。后者要求 Ubuntu x86_64、cc、glibc ucontext 及 GNU ld 的 --wrap 支持。测试捕获 B_HOST_REAL_MM_LIFECYCLE: PASS 并断言进程返回码。失败优先看 host-python-tests.log。Linux 使用真实内存管理源文件和模拟页池；RV64 使用真实页分配。两个用例的时间片事件均为注入，首次用户返回由测试边界承接。禁止据此标注硬件抢占 PASS。

A3 用户定时分支接入请遵循 B_PHASE2_A_INTERFACE_REQUEST.md。当前完整生产用户态链保持 BLOCKED_BY_A。若任何组失败或未运行，不得提交为完整验收通过。
