# 联合实验与复现

## 1. 准备本地环境

在 Linux 安装 Bash、GNU Make 4.3 或更新版本、Python 3、RISC-V 裸机 GCC 与配套 binutils、带 OpenSBI 的 QEMU。使用可写的源码目录和临时目录。内核、用户程序、探针和镜像均从当前源码生成。默认验证无需网络、旧分支、Git 凭据或已有镜像。

```bash
bash tools/verify_main.sh
```

[验证脚本](../../../tools/verify_main.sh)遇错即停，并在第一行打印新的临时目录。GCC 14.2 的默认 ISA 设置会对部分 CSR 指令报错，构建时自动探测编译器对 `-misa-spec=2.2` 的支持。若 QEMU 报找不到 BIOS，请检查固件目录中的 `opensbi-riscv64-generic-fw_dynamic.bin`。解包安装的 QEMU 可能需要通过包装命令增加 `-L 固件目录`。

## 2. 构建和来源核对

脚本分别构建 Shell、runtime 工作负载及各自的 trace 开关组合。每组单独清理并检查 init.elf 和 kernel.elf。只需编译一组时可执行以下命令。

```bash
set -eu
make MODE=phase3 B_A_P4=1 B_FS_V1=1 B_P4_INTEGRATED=1 B_P4_SHELL=1 P4_TRACE=1 clean
make MODE=phase3 B_A_P4=1 B_FS_V1=1 B_P4_INTEGRATED=1 B_P4_SHELL=1 P4_TRACE=1 all
```

| 本地输入 | 历史来源 | 用途 |
|---|---|---|
| [mm.h](../../../include/kernel/mm.h)、[aspace.c](../../../mm/aspace.c) | A `6deeb29da54548536e368966bfc53fee7ceb0527` | 直接编译原受测实现，按页统计用户映射字节 |
| [b49_user_probe.c](../../../tests/b49_user_probe.c) | B `42b37f3f9f7378bdcdf0a373896f0e52f2b35563` | 直接使用已在主树中的探针 |

以上提交号仅用于溯源。可在根目录运行 `sha256sum -c docs/contracts/build-inputs.sha256` 核对三份输入。Git 检出默认以 HEAD 标记 trace，未提交改动不包含在该标记中。无 Git 信息时使用 `source-archive`，正式归档时应另记实际源码版本及校验值。历史分支对照脚本仍要求相应旧版本，不属于本页默认验证流程。

## 3. 双启动演示

脚本在临时目录生成新镜像，运行开启 trace 的 Shell。[测试脚本](../../../tests/b49_shell.py)首次启动执行目录创建、相对路径、管道、重定向、fsstat 和用户态探针，第二次读回同一磁盘的文件。预期标记依次包括 `B49_USER_PASS`、`B49_REBOOT_PASS`。最终检查两次 QEMU 退出码和 fsck 结果。查看临时目录下的 `result/first/serial.log`、`result/reboot/serial.log` 和 `result/fsck.json`。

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
