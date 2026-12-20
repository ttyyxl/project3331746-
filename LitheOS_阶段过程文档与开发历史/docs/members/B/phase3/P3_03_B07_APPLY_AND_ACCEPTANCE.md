# P3-03-B07 应用与验收

在 `~/LitheOS-B-phase3` 解压增量 ZIP，覆盖同名文件。

先检查：

```bash
cd ~/LitheOS-B-phase3
git diff --check
git status -sb
python3 -B -m unittest discover -s tests -p 'test_user_syscall_runtime.py' -v
```

再执行全量测试：

```bash
set -o pipefail
python3 -B -m unittest discover -s tests -p 'test_*.py' -v 2>&1 | tee /tmp/p3-03-b07-full-tests.log
```

RV64 验收：

```bash
riscv64-unknown-elf-gcc --version | head -n 1
qemu-system-riscv64 --version | head -n 1
set -o pipefail
make -B MODE=phase3 2>&1 | tee /tmp/p3-03-b07-gcc-build.log
riscv64-unknown-elf-readelf -h build/phase3/init.elf
riscv64-unknown-elf-readelf -h build/phase3/kernel.elf
make MODE=phase3 run 2>&1 | tee build/phase3/p3-03-b07-acceptance.log
```

验收标记及错误扫描：

```bash
sed '1d; /^(qemu)/,$d' build/phase3/p3-03-b07-acceptance.log | grep -E 'P3-02:|P3-03-B01:|P3-03-B02:|P3-03-B03:|P3-03-B07:'
sed '1d; /^(qemu)/,$d' build/phase3/p3-03-b07-acceptance.log | grep -niE 'PANIC|FAIL|unexpected|fault' || true
git diff --check
```

只有所有测试和串口标记通过后，才能把 B07 标记为 RV64/QEMU PASS。当前 ZIP 不包含真实环境验收结论。
