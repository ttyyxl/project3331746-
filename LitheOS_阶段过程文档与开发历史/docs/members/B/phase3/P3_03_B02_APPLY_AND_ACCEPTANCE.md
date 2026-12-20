# P3-03-B02 overlay 应用与 Ubuntu 验收

本 ZIP 是基于 B `dev-B-phase3` 提交 `b7598105962eabb39b1e21e12fa869506a439ca7` 的增量覆盖包，不是完整仓库。

## 1. 应用前检查

```bash
cd ~/LitheOS-B-phase3

git branch --show-current
git rev-parse HEAD
git status -sb
```

必须满足：
- 当前分支为 `dev-B-phase3`；
- HEAD 为 `b7598105962eabb39b1e21e12fa869506a439ca7`；
- 工作区干净。

若 HEAD 不一致或工作区有修改，停止，不要直接覆盖；先把新的状态发回审查。

## 2. 解压覆盖

假设 ZIP 已放入 VMware 共享目录：

```bash
unzip -o \
  "/mnt/hgfs/vmwareshare/project3331746-/P3-03-B02-multiprocess-scheduling-overlay.zip" \
  -d ~/LitheOS-B-phase3
```

## 3. 检查改动范围

```bash
cd ~/LitheOS-B-phase3

git status --short
git diff --check
git diff --stat
git diff --name-only
```

生产代码仅允许修改 `kernel/init.c`、`user/init.c`；测试仅允许修改 `tests/test_user_syscall_runtime.py`。新增文件仅为本工作包说明、清单和验收文档。不得出现 A 或 C 生产源码改动。

## 4. 自动化测试

```bash
python3 -B -m unittest discover \
  -s tests \
  -p 'test_user_syscall_runtime.py' -v

python3 -B -m unittest discover \
  -s tests \
  -p 'test_proc_fork_wait_host.py' -v

python3 -B -m unittest discover \
  -s tests \
  -p 'test_proc_timeslice_host.py' -v

python3 -B -m unittest discover \
  -s tests \
  -p 'test_proc_sleep_host.py' -v

python3 -B -m unittest discover \
  -s tests \
  -p 'test_*.py' -v \
  2>&1 | tee /tmp/p3-03-b02-python-tests.log
```

全量测试必须以 unittest 最终 `Ran ... tests` 和 `OK` 为准；如有失败，停止后续提交。

## 5. GCC 10.2.0 强制生产构建

```bash
riscv64-unknown-elf-gcc --version | head -n 1
qemu-system-riscv64 --version | head -n 1

set -o pipefail
make -B MODE=phase3 2>&1 | tee /tmp/p3-03-b02-forced-build.log

riscv64-unknown-elf-readelf -h -l build/phase3/init.elf \
  > /tmp/p3-03-b02-init-readelf.log
riscv64-unknown-elf-readelf -h -l build/phase3/kernel.elf \
  > /tmp/p3-03-b02-kernel-readelf.log

riscv64-unknown-elf-nm build/phase3/init.elf | \
  grep -E ' main$| run_process_batch$| fork$| wait$| sleep$| uptime$'
```

确认 INIT ELF 为 ELF64、RISC-V、ET_EXEC，且 `run_process_batch`、`main` 和所需用户态 wrapper 已链接。保留完整构建与 readelf 输出。

## 6. QEMU 6.2.0 生产运行

使用全新日志文件，不覆盖 P3-02、B01 历史证据：

```bash
set -o pipefail
make MODE=phase3 run 2>&1 | tee \
  build/phase3/p3-03-b02-multiprocess-stress.log
```

QEMU 在 INIT 退出后会继续留在内核调度器空闲循环；看到全部成功标记后按 `Ctrl+C` 结束 QEMU，并保留日志。重点检查：

```bash
grep -nE \
'Init:|P3-02:|P3-03-B01:|P3-03-B02:|PANIC|panic|FAIL|fault|unexpected' \
build/phase3/p3-03-b02-multiprocess-stress.log
```

必须出现：

```text
Init: embedded ELF published
H2: starting scheduler
Init: user exit status 7
P3-02: init exit status=7; user syscall probe PASS
P3-03-B01: user process runtime PASS
P3-03-B02: multi-process scheduling stress PASS
```

不得出现 `P3-03-B02 ... FAIL`、PANIC、用户异常或 unexpected exit。若缺少任一成功标记，不得宣称 B02 QEMU 验收通过。

## 7. 实际验收证据归档

本次已在 Ubuntu 22.04.5 环境完成：

- GCC 10.2.0 强制生产构建：PASS。
- QEMU 6.2.0 生产运行：PASS。
- 全量 Python 测试：48/48 PASS。
- INIT 和 Kernel ELF 检查：PASS。

证据目录：

/tmp/P3_03_B02_FINAL_EVIDENCE_20261216

原始证据 ZIP：

/mnt/hgfs/vmwareshare/project3331746-/P3-03-B02-original-evidence.zip

代码提交和远程推送将在验收审查完成后单独记录。
