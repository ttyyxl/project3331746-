# 联合实验与复现

## 1. 准备历史依赖

在 Linux 的独立工作副本根目录使用 Bash、Git、GNU Make 4.3 或更新版本、Python 3、RISC-V 裸机 GCC 和带 OpenSBI 的 QEMU。下面的地址要求有原 GitHub 仓库读权限。若比赛仓库已包含两笔对象，可跳过 fetch。实际构建不需要切换分支。

```bash
set -eu
src=https://github.com/ttyyxl/project3331746-.git
git fetch "$src" refs/heads/feat/a-p3-user-bytes refs/heads/dev-B-phase4
git cat-file -e 6deeb29da54548536e368966bfc53fee7ceb0527:mm/aspace.c
git cat-file -e 42b37f3f9f7378bdcdf0a373896f0e52f2b35563:tests/b49_user_probe.c
export B_MM_REPO="$PWD"
```

[内存准备工具](../../../tools/b_mm.py)从第一笔提取 mm.h 和 aspace.c。第二笔用于用户态探针。比赛移交前应在独立检出运行上述对象检查。只推送 main 不能保证携带其他分支历史。

## 2. 内核构建

在同一个 Bash 终端执行。GCC 14.2 默认汇编配置在 rv64ima 下拒绝部分 CSR 指令，以下命令用 ISA 2.2 兼容配置。无需改动 Makefile。

```bash
set -eu
for mode in B_P4_SHELL=1 B_WORKLOAD=runtime; do
  for trace in 0 1; do
    args=(MODE=phase3 B_A_P4=1 B_FS_V1=1 B_P4_INTEGRATED=1 "$mode"
          P4_TRACE="$trace" B_TRACE_REV="$(git rev-parse HEAD)"
          "CC=riscv64-unknown-elf-gcc -misa-spec=2.2")
    make "${args[@]}" clean
    make -B "${args[@]}" all
  done
done
```

## 3. 双启动演示

以下脚本生成新的临时镜像，使用开启 trace 的 Shell。QEMU 需要能定位 opensbi-riscv64-generic-fw_dynamic.bin。云端解包安装的 QEMU 通过包装命令追加 `-L` 和固件目录，系统安装通常使用默认搜索路径。

```bash
set -eu
out=$(mktemp -d)
echo "$out"
cc="riscv64-unknown-elf-gcc -misa-spec=2.2"
make -C user OUT="$out/user" CC="$cc" all check-programs
git show 42b37f3f9f7378bdcdf0a373896f0e52f2b35563:tests/b49_user_probe.c > "$out/probe.c"
$cc -march=rv64ima -mabi=lp64 -mcmodel=medany -msmall-data-limit=0 \
  -std=c11 -O2 -g -ffreestanding -fno-builtin -fno-stack-protector -fno-pie \
  -Wall -Wextra -Werror -Iinclude -Iuser/include -nostdlib -nostartfiles \
  -static -no-pie -Wl,--build-id=none -Wl,-z,max-page-size=4096 -Wl,-T,user/user.ld \
  user/crt0.S "$out/probe.c" user/syscall.c -o "$out/user/bin/bprobe"
python3 -B tools/b_p4_image.py --programs "$out/user/bin" --mkfs tools/mkfs/mkfs.py --out "$out/shell.img" --probe
python3 -B tests/b49_shell.py --kernel build/phase3-v1-a-p4-shell/kernel.elf \
  --image "$out/shell.img" --out "$out/result" --fsck tools/fsck/main.py
```

在 `5922ba0` 上用 GCC 14.2.0 与 QEMU 10.0.13 验证。四组内核均构建成功。第一次启动观测到 `B49_RELATIVE_OK` 和 `B49_USER_PASS`，第二次从同盘验证文件内容。两次退出码均为 0，fsck 通过。检查 `$out/result/first/serial.log` 和 `$out/result/reboot/serial.log`。实际交互见[测试脚本](../../../tests/b49_shell.py)。

## 4. 历史断电矩阵

| 组别 | 通过 / 总数 | 通过比例 | 含义 |
|---|---:|---|---|
| 日志首次恢复 | 262 / 262 | ██████████ 100% | 成功写前缀被截断后恢复 |
| 恢复中再次中断 | 637 / 637 | ██████████ 100% | 以首次恢复样本为父盘再次截断 |
| 无日志对照 | 61 / 83 | ███████▎ 73.5% | 22 个结构失败保留为反例 |

范围限于单 hart、有序成功的 512 B 写前缀。A 重新执行 fsck 并核对终盘，未重跑 QEMU。原 trace 标签为 `559d64e`，归属依据见[源码比较](../../evidence/ABC/A_ABC_FINAL_AUDIT/B411_INDEPENDENT_AUDIT/source-comparison.json)。本次双启动不覆盖该矩阵。

在根目录核对已归档的逐例 fsck 结果。此命令读取历史报告，不执行新恢复。

```bash
python3 - <<'PY'
from pathlib import Path
import json, collections
d = Path('docs/evidence/ABC/A_ABC_FINAL_AUDIT/B411_INDEPENDENT_AUDIT')
summary = json.loads((d / 'summary.json').read_text())
cases = [json.loads((d / f'case-{i}.json').read_text()) for i in range(982)]
# 逐例 fsck 的 INVALID 需按 structural_ok 区分失败类型。
counts = collections.Counter('STRUCT_FAIL' if c['structural_ok'] is False else c['status'] for c in cases)
assert counts == summary['counts'] and len(cases) == summary['cases']
print(counts)
PY
```

完整重放还需要 b411 原始归档。按[独立审计报告](../../evidence/ABC/A_ABC_FINAL_AUDIT/B411_INDEPENDENT_AUDIT/A独立审计结论.md)核对归档 SHA256，再查[原始数据审计程序](../../evidence/ABC/A_ABC_FINAL_AUDIT/scripts/audit_b411_evidence.py)的输入要求。
