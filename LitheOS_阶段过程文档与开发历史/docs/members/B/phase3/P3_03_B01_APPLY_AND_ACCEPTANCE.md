# P3-03-B01 overlay 应用与 Ubuntu 验收

本 ZIP 是基于 B `dev-B-phase3` 提交 `68391fc` 的增量覆盖包，不是完整仓库。

## 应用前

```bash
cd ~/LitheOS-B-phase3
git branch --show-current
git rev-parse HEAD
git status -sb
```

必须确认：
- 分支为 `dev-B-phase3`；
- HEAD 为 `68391fc16b8b373c0d180d0c147d8bcb439c4bd8`；
- 工作区干净。

如果不满足，先停止，不要直接覆盖。

## 解压覆盖

假设 ZIP 已放在 VMware 共享目录：

```bash
unzip -o \
  "/mnt/hgfs/vmwareshare/project3331746-/P3-03-B01-user-process-runtime-overlay.zip" \
  -d ~/LitheOS-B-phase3
```

## 检查改动范围

```bash
cd ~/LitheOS-B-phase3

git status --short
git diff --check
git diff --stat
git diff --name-only
```

本包只修改 B 的 syscall/user runtime/INIT/测试文件，并新增 P3-03-B01 说明和清单。不得出现 A 或 C 生产源码修改。

## 运行测试

```bash
python3 -B -m unittest discover \
  -s tests \
  -p 'test_syscall_host.py' -v

python3 -B -m unittest discover \
  -s tests \
  -p 'test_user_syscall_runtime.py' -v

python3 -B -m unittest discover \
  -s tests \
  -p 'test_*.py' -v
```

## GCC 10.2.0 生产构建

```bash
make clean MODE=phase3
make MODE=phase3

riscv64-unknown-elf-readelf -h -l build/phase3/init.elf
riscv64-unknown-elf-readelf -h -l build/phase3/kernel.elf
```

## QEMU 6.2.0 生产验收

不要覆盖 P3-02 历史日志，使用新文件：

```bash
set -o pipefail
make MODE=phase3 run 2>&1 | tee build/phase3/p3-03-b01-user-process-runtime.log
```

验收应确认 INIT 最终退出状态仍为 7，并出现：

```text
Init: user exit status 7
P3-02: init exit status=7; user syscall probe PASS
```

该退出标记只有在 INIT 中新增的 sbrk、fork、wait、copyout 失败重试、子进程退出回收和父子堆隔离检查全部通过后才会出现。

## 提交前

当前先不要 commit/push。先把：
- 全量 unittest 输出；
- GCC 生产构建输出；
- 两个 ELF 的 readelf 输出；
- `p3-03-b01-user-process-runtime.log`；
- `git status --short`、`git diff --stat`、`git diff --check`

发回审查。确认后再提交和推送。
