# P3-03-B03 overlay 应用与 Ubuntu 验收

基线：`dev-B-phase3`，`789ba902b3454f4431edfc4e05f8d263df2cd271`。
本 ZIP 是增量覆盖包，不是完整仓库。

## 1. 应用前检查

```bash
cd ~/LitheOS-B-phase3

git branch --show-current
git rev-parse HEAD
git status -sb
```

必须满足：
- 分支为 `dev-B-phase3`；
- HEAD 为 `789ba902b3454f4431edfc4e05f8d263df2cd271`；
- 工作区干净。

不满足时停止，不要覆盖；先把状态发回审查。

## 2. 解压覆盖

将 ZIP 放入 `/mnt/hgfs/vmwareshare/` 后执行：

```bash
unzip -o \
  /mnt/hgfs/vmwareshare/P3-03-B03-capacity-orphan-reap-overlay.zip \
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

只允许出现 manifest 列出的 B-owned 修改文件及 3 个新增说明文件。不得出现 A 或 C 生产代码改动。

## 4. 自动化测试

先执行专项测试：

```bash
python3 -B -m unittest discover \
  -s tests -p 'test_user_syscall_runtime.py' -v
python3 -B -m unittest discover \
  -s tests -p 'test_proc_fork_wait_host.py' -v
python3 -B -m unittest discover \
  -s tests -p 'test_proc_exit_host.py' -v
```

再执行全量测试并保存原始输出：

```bash
set -o pipefail
python3 -B -m unittest discover \
  -s tests -p 'test_*.py' -v \
  2>&1 | tee /tmp/p3-03-b03-full-tests.log
```

必须以最终 `Ran ... tests` 和 `OK` 为准。

## 5. GCC 10.2.0 强制构建与 ELF 检查

```bash
riscv64-unknown-elf-gcc --version | head -n 1
qemu-system-riscv64 --version | head -n 1

set -o pipefail
make -B MODE=phase3 2>&1 | tee /tmp/p3-03-b03-build.log

riscv64-unknown-elf-readelf -h -l build/phase3/init.elf \
  | tee /tmp/p3-03-b03-init-readelf.log
riscv64-unknown-elf-readelf -h -l build/phase3/kernel.elf \
  | tee /tmp/p3-03-b03-kernel-readelf.log
```

确认 INIT 与 Kernel 均为 ELF64、RISC-V、ET_EXEC。

## 6. QEMU 6.2.0 生产验收

使用全新日志，不覆盖 B01/B02 历史证据：

```bash
set -o pipefail
make MODE=phase3 run 2>&1 | tee \
  build/phase3/p3-03-b03-capacity-orphan-acceptance.log
```

INIT 完成并出现标记后，按 `Ctrl+C` 结束 QEMU。

检查：

```bash
grep -nE \
'Init:|P3-02:|P3-03-B01:|P3-03-B02:|P3-03-B03:|PANIC|panic|FAIL|fault|unexpected' \
build/phase3/p3-03-b03-capacity-orphan-acceptance.log
```

必须出现：

```text
P3-02: init exit status=7; user syscall probe PASS
P3-03-B01: user process runtime PASS
P3-03-B02: multi-process scheduling stress PASS
P3-03-B03: process capacity and orphan reaping PASS
```

不得出现 B01/B02/B03 FAIL、PANIC、用户异常或 unexpected exit。

## 7. 证据归档

保留：
- `/tmp/p3-03-b03-full-tests.log`
- `/tmp/p3-03-b03-build.log`
- `/tmp/p3-03-b03-init-readelf.log`
- `/tmp/p3-03-b03-kernel-readelf.log`
- `build/phase3/p3-03-b03-capacity-orphan-acceptance.log`

代码提交与本次过程记录分开处理。未经验收审查，不要提交或推送。
