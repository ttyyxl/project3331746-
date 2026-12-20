# P3-03-B09/B10 增量包应用与 Ubuntu 验收

本包基于 `dev-B-phase3` 的 B08 提交：

`502b335ee7f9e1e5ef3ecd888244e2d44a689d3b`

ZIP 为增量覆盖包，不是完整仓库。它不覆盖 `kernel/proc.c`、B08 的 WAIT 修复及其新增 Host 测试，也不覆盖 A/C 生产代码。

注意：你上传的 B08 source-audit ZIP 的审计基线是 `d8fc265`，早于 B08 最终提交；该快照也没有收录 `kernel/proc_internal.h` 和 `kernel/sync_internal.h`。因此本包按已确认的当前提交 `502b335` 作为覆盖基线，只修改 B08 未触及的三个既有文件，不替换 B08 的 `kernel/proc.c` / 测试或上述私有头文件。新增 Host 测试会在你的当前仓库中使用这些真实文件编译。

## 1. 覆盖前检查

```bash
cd ~/LitheOS-B-phase3

echo "===== BRANCH ====="
git branch --show-current

echo "===== HEAD ====="
git rev-parse HEAD

echo "===== WORKING TREE ====="
git status -sb
```

必须确认：

- 分支为 `dev-B-phase3`；
- HEAD 为 `502b335ee7f9e1e5ef3ecd888244e2d44a689d3b`；
- 工作区干净。

若 HEAD 不一致或工作区已有修改，停止，不要覆盖。

## 2. 检查并覆盖 ZIP

将 ZIP 放入 VMware 共享目录 `/mnt/hgfs/vmwareshare/` 后执行：

```bash
unzip -t \
  /mnt/hgfs/vmwareshare/P3-03-B09-B10-b-only-closure-overlay.zip

unzip -o \
  /mnt/hgfs/vmwareshare/P3-03-B09-B10-b-only-closure-overlay.zip \
  -d ~/LitheOS-B-phase3

cd ~/LitheOS-B-phase3

echo "===== DIFF CHECK ====="
git diff --check

echo "===== CHANGE SUMMARY ====="
git diff --stat

echo "===== CHANGED FILES ====="
git status -sb
```

预期修改的既有文件仅有：

- `kernel/init.c`
- `user/init.c`
- `tests/test_user_syscall_runtime.py`

预期新增：

- `tests/proc_snapshot_host_selftest.c`
- `tests/test_proc_snapshot_host.py`
- 本工作包的说明、清单和验收文件。

不得出现对 `kernel/proc.c`、`kernel/proc_internal.h`、`kernel/sync_internal.h`、A 的 `arch/` / `mm/` 生产代码、C 文件系统代码或冻结 UAPI 的覆盖。

## 3. B09：实际 proc_snapshot Host 测试

```bash
python3 -B -m unittest discover \
  -s tests \
  -p 'test_proc_snapshot_host.py' -v
```

该测试编译并运行仓库当前的真实 `kernel/proc.c`、`kernel/runqueue.c`，不替换 `proc_snapshot()` 实现。Host 支持文件只替代页分配和架构依赖。

检查范围：

- `version`、PID、PPID、进程状态；
- `user_ticks`、`context_switches`、`user_bytes` 字段的原样复制；
- 进程名复制和完整 NUL 终止；
- `cap=0`、`cap=1`、超大容量边界；
- 进程释放后不再出现在快照中；
- 测试创建的内核栈全部释放。

此 Host 测试只验证 B 的快照序列化，不模拟真实调度器或 A 的地址空间统计。

## 4. 用户态 INIT 源码契约测试

```bash
python3 -B -m unittest discover \
  -s tests \
  -p 'test_user_syscall_runtime.py' -v
```

检查 B09 新增的用户态快照断言、状态映射、进程名和验收标记。

## 5. 全量 Python 回归

```bash
set -o pipefail

python3 -B -m unittest discover \
  -s tests \
  -p 'test_*.py' -v \
  2>&1 | tee /tmp/p3-03-b09-b10-full-tests.log
```

B08 最终基线为 51 项；本包增加 2 项用户态源码契约测试和 1 项 Host 测试。若其他测试集合没有变化，预期为 54 项。以实际 `Ran ... tests` 和 `OK` 为准，不得仅根据预期数量判定通过。

## 6. GCC 10.2.0 强制生产构建与 ELF 检查

```bash
echo "===== GCC ====="
riscv64-unknown-elf-gcc --version | head -n 1

echo "===== QEMU ====="
qemu-system-riscv64 --version | head -n 1

set -o pipefail
make -B MODE=phase3 2>&1 | tee /tmp/p3-03-b09-b10-build.log

riscv64-unknown-elf-readelf -h -l \
  build/phase3/init.elf \
  > /tmp/p3-03-b09-b10-init-readelf.log

riscv64-unknown-elf-readelf -h -l \
  build/phase3/kernel.elf \
  > /tmp/p3-03-b09-b10-kernel-readelf.log
```

确认工具链为 GCC 10.2.0、QEMU 为 6.2.0；INIT 和 Kernel 均为 ELF64 / RISC-V，构建无错误。

## 7. QEMU 6.2.0 生产运行

使用全新日志，不覆盖之前 B01/B02/B03/B07/B08 证据：

```bash
set -o pipefail

make MODE=phase3 run 2>&1 | tee \
  build/phase3/p3-03-b09-b10-acceptance.log
```

预期保留已有标记，并新增：

```text
P3-02: init exit status=7; user syscall probe PASS
P3-03-B01: user process runtime PASS
P3-03-B02: multi-process scheduling stress PASS
P3-03-B03: process capacity and orphan reaping PASS
P3-03-B07: meminfo syscall PASS
P3-03-B09: process snapshot accounting PASS
P3-03-B10: B-owned production runtime closure PASS
```

INIT 返回既有退出状态 7 后，在 QEMU monitor 输入 `quit` 退出。若任一标记缺失、出现 FAIL、PANIC、用户异常或 unexpected exit，不得判定生产验收通过。

## 8. 错误扫描和最终检查

```bash
sed '1d; /^(qemu)/,$d' \
  build/phase3/p3-03-b09-b10-acceptance.log \
  | grep -niE 'PANIC|FAIL|unexpected|fault' || true

git diff --check

git status -sb

git diff --stat
```

人工确认扫描结果；不要将 QEMU 命令回显或 monitor 提示误判为内核错误。

全部通过后再暂存、审查、提交和推送。本包不自动执行 Git commit / push。

## 9. 本包明确不覆盖的跨成员依赖

- `procinfo_v1.user_bytes` 的实际含义和数值来源仍依赖 A 的地址空间统计接口。本包只验证 `proc_snapshot()` 对该字段的原样复制，不伪造实际内存占用统计。
- Fork 的 cwd/FD 引用复制、Exit/Wait 的 C 文件资源释放及孤儿文件资源回收仍依赖 C 的文件系统对象生命周期接口。
- 生产磁盘 `SYS_EXEC` 仍依赖 C 的路径查找和文件读取接口；本包不把隔离 `exec-probe` 视为生产磁盘 Exec。
- `SYS_FSSTAT` 仍依赖 C 的文件系统统计接口。
