# P3-03-B08 增量包覆盖与 Ubuntu 验收

## 1. 覆盖前检查

在 Ubuntu 22.04.5 虚拟机执行：

```bash
cd ~/LitheOS-B-phase3

git branch --show-current
git status -sb
git rev-parse HEAD
```

确认分支为 `dev-B-phase3`，当前基线为 `d8fc2654d0a3c8e6a40d4f51a39eb9bbf603b4d6`，并确认没有未提交修改。若工作区已有其他工作包修改，不要覆盖；先备份或另行协调。

## 2. 检查并覆盖 ZIP

```bash
unzip -t /mnt/hgfs/vmwareshare/P3-03-B08-b-only-closure-overlay.zip

unzip -o \
  /mnt/hgfs/vmwareshare/P3-03-B08-b-only-closure-overlay.zip \
  -d ~/LitheOS-B-phase3

cd ~/LitheOS-B-phase3

git diff --check
git status -sb
git diff --stat
```

本包只覆盖 manifest 列出的文件，不包含完整仓库，也不覆盖 `Makefile`、A 的 `arch/` / `mm/` 生产代码、C 文件系统代码或冻结 UAPI。

## 3. 全量 Python / Host 回归

```bash
set -o pipefail

python3 -B -m unittest discover \
  -s tests \
  -p 'test_*.py' -v \
  2>&1 | tee /tmp/p3-03-b08-full-tests.log
```

必须以 `Ran ... tests` 和 `OK` 结束。重点确认：

- `test_proc_fork_wait_host.py` 通过；
- `test_syscall_host.py` 通过；
- Exec image / Exec commit Host 测试通过；
- UAPI ABI 编译检查通过。

## 4. GCC 10.2.0 生产构建

```bash
riscv64-unknown-elf-gcc --version | head -n 1
qemu-system-riscv64 --version | head -n 1

set -o pipefail
make -B MODE=phase3 2>&1 | tee /tmp/p3-03-b08-phase3-build.log

riscv64-unknown-elf-readelf -h build/phase3/init.elf
riscv64-unknown-elf-readelf -h build/phase3/kernel.elf
```

确认目标工具链为 GCC 10.2.0，QEMU 为 6.2.0；两个 ELF 均为 ELF64 / RISC-V，构建无错误。

## 5. QEMU 生产模式验收

```bash
mkdir -p build/phase3
set -o pipefail
make MODE=phase3 run 2>&1 | tee build/phase3/p3-03-b08-phase3-acceptance.log
```

QEMU 输出应保留已有生产标记：

```text
P3-02: init exit status=7; user syscall probe PASS
P3-03-B01: user process runtime PASS
P3-03-B02: multi-process scheduling stress PASS
P3-03-B03: process capacity and orphan reaping PASS
P3-03-B07: meminfo syscall PASS
```

运行结束后在 QEMU monitor 输入 `quit` 退出。

## 6. Exec 专项 RV64/QEMU 验收

此模式只用于验证现有 B Exec 核心，不改变生产 `SYS_EXEC` 的 `-ENOSYS` 行为。

```bash
set -o pipefail
make -B MODE=exec-probe 2>&1 | tee /tmp/p3-03-b08-exec-build.log

mkdir -p build/exec-probe
make MODE=exec-probe run 2>&1 | tee build/exec-probe/p3-03-b08-exec-acceptance.log
```

预期至少出现：

```text
Exec probe: invalid path pointer rollback PASS
Exec probe: missing path failure preserved old image PASS
Exec probe: malformed ELF rollback PASS
Exec probe: replacement 1 PID and kernel stack preserved PASS
Exec probe: replacement 2 PID and kernel stack preserved PASS
Exec probe: replacement 3 PID and kernel stack preserved PASS
Exec probe: replacement 4 PID and kernel stack preserved PASS
Exec probe: argv and fresh BSS validation PASS
Exec probe: timer after replacement PASS
Exec probe: four successful replacements and page recovery PASS
H2: exec probe PASS
```

实际输出顺序以串口日志为准。运行结束后在 QEMU monitor 输入 `quit`。

## 7. 错误扫描与证据保留

```bash
sed '1d; /^(qemu)/,$d' \
  build/phase3/p3-03-b08-phase3-acceptance.log \
  | grep -niE 'PANIC|FAIL|unexpected|fault' || true

sed '1d; /^(qemu)/,$d' \
  build/exec-probe/p3-03-b08-exec-acceptance.log \
  | grep -niE 'PANIC|FAIL|unexpected|fault' || true

git diff --check
git status -sb
```

人工确认错误扫描结果；不要把 QEMU 命令回显或 monitor 提示误判为内核错误。保留两份原始日志、构建日志和全量 Python 测试日志，不覆盖此前证据。

完成以上步骤后，再整理过程记录、暂存、提交和推送。本包本身不执行 Git commit / push。
