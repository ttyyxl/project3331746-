#!/usr/bin/env bash
# Run from a clean export of C 89c56483d1db38b0357ae68229cceaaa51e1287e.
set -euo pipefail
package=$(cd -- "$(dirname -- "$0")" && pwd)
git apply --check "$package/../../evidence/B_P3_U16/joint-on-C-eea0400.patch"
git apply "$package/../../evidence/B_P3_U16/joint-on-C-eea0400.patch"
git apply --check "$package/C9-tests.patch"
git apply "$package/C9-tests.patch"
out=$(mktemp -d /tmp/lithe-c9-reproduce.XXXXXXXX)
make -C user OUT="$out/user" all check > "$out/user.log" 2>&1
for kind in 0 1 2 plain; do
    guest_kind=$kind
    if test "$kind" = plain; then
        guest_kind=0
        make MODE=bc-fs-probe P3_SHELL=1 UART_INPUT=1 BUILD="$out/kernel-$kind" > "$out/build-$kind.log" 2>&1
    else
        make MODE=bc-fs-probe P3_SHELL=1 UART_INPUT=1 BUILD="$out/kernel-$kind" C9_CASE="$kind" > "$out/build-$kind.log" 2>&1
    fi
    riscv64-unknown-elf-gcc -march=rv64ima -mabi=lp64 -mcmodel=medany -msmall-data-limit=0 -ffreestanding -fno-builtin -fno-stack-protector -fno-pie -O2 "-DC9_CASE=$guest_kind" -Iinclude -Iuser/include -nostdlib -static -no-pie -Wl,--build-id=none -Wl,-T,user/user.ld user/crt0.S tests/p3_c9_guest.c user/syscall.c -o "$out/user/bin/probe"
    python3 -B tools/p3_console_fixture.py "$out/user/bin" "$out/image-$kind.img" > "$out/fixture-$kind.log"
    python3 -B tools/p3_c9_regression.py "$out/kernel-$kind/kernel.elf" "$out/image-$kind.img" > "$out/serial-$kind.log" 2>&1
done
printf 'Evidence saved in %s\n' "$out"
