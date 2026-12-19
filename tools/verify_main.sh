#!/usr/bin/env bash
# 从本地源码构建四种组合并执行同盘重启验证。所有测试产物写入新的临时目录。
set -euo pipefail
cd "$(dirname "$0")/.."
out=$(mktemp -d "${TMPDIR:-/tmp}/lithe-main.XXXXXXXX")
out=$(cd "$out" && pwd)
echo "验证目录 $out"
cc=${CC:-riscv64-unknown-elf-gcc}
# GCC 14 默认的 ISA 规范把 CSR 指令从基础指令集拆出。
if "$cc" -misa-spec=2.2 -march=rv64ima -mabi=lp64 -x c -c /dev/null -o /dev/null 2>/dev/null; then
    cc="$cc -misa-spec=2.2"
fi
for mode in B_P4_SHELL=1 B_WORKLOAD=runtime; do
    for trace in 0 1; do
        build="$out/${mode%%=*}-$trace"
        args=(MODE=phase3 B_A_P4=1 B_FS_V1=1 B_P4_INTEGRATED=1 "$mode"
              P4_TRACE="$trace" BUILD="$build" "CC=$cc")
        make "${args[@]}" clean
        make "${args[@]}" all
        test -s "$build/kernel.elf"
        test -s "$build/init.elf"
        echo "构建通过 $mode P4_TRACE=$trace"
    done
done
make -C user OUT="$out/user" CC="$cc" all check-programs
$cc -march=rv64ima -mabi=lp64 -mcmodel=medany -msmall-data-limit=0 \
  -std=c11 -O2 -g -ffreestanding -fno-builtin -fno-stack-protector -fno-pie \
  -Wall -Wextra -Werror -Iinclude -Iuser/include -nostdlib -nostartfiles \
  -static -no-pie -Wl,--build-id=none -Wl,-z,max-page-size=4096 -Wl,-T,user/user.ld \
  user/crt0.S tests/b49_user_probe.c user/syscall.c -o "$out/user/bin/bprobe"
python3 -B tools/b_p4_image.py --programs "$out/user/bin" --mkfs tools/mkfs/mkfs.py --out "$out/shell.img" --probe
python3 -B tests/b49_shell.py --kernel "$out/B_P4_SHELL-1/kernel.elf" \
  --image "$out/shell.img" --out "$out/result" --fsck tools/fsck/main.py
