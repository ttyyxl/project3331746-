set -euxo pipefail
out=$1
mkdir "$out"
git archive 79e07d8 Makefile arch include kernel mm drivers tests tools docs/evidence/A_P4_BOOT_CONFIG/runs | tar xf - -C "$out"
make -C "$out" MODE=config-probe all
cc -std=c11 -O2 -Wall -Wextra -Werror -I"$out/include" -DBOOT_CONFIG_HOST_TEST "$out/drivers/boot_config.c" "$out/tests/boot_config_host.c" -o "$out/config"
timeout 5 "$out/config"
for src in runtime_trace_host runtime_trace_context_host runtime_trace_tx_host; do
    cc -std=c11 -O2 -Wall -Wextra -Werror -I"$out/include" -DTRACE_HOST_TEST "$out/drivers/trace.c" "$out/drivers/trace_codec.c" "$out/tests/$src.c" -o "$out/$src"
    timeout 5 "$out/$src"
done
rev=$(git rev-parse 79e07d8)
printf 'CFLAGS += -UTRACE_GIT_COMMIT -DTRACE_GIT_COMMIT=\\"%s\\"\n' "$rev" >"$out/provenance.mk"
make -C "$out" -f Makefile -f provenance.mk MODE=block-write-trace WRITE_CONTEXT_VERIFY=1 all
truncate -s 16M "$out/zero.img"
python3 -B tools/crash/capture.py --base "$out/zero.img" --workload tests/workloads/block-probe.json --kernel "$out/build/block-write-trace/kernel.elf" --out "$out/probe"
python3 -B tools/crash/rebuild.py --base "$out/zero.img" --trace "$out/probe/trace.txt" --all --out "$out/cuts"
cmp "$out/cuts/cut-12.img" "$out/probe/disk.img"
PYTHONPATH=tools/crash python3 -B - "$out" <<'PY'
import sys
from pathlib import Path
from core import parse
events,writes=parse(Path(sys.argv[1])/'probe/trace.txt',disk_version=0)
phases='NONE LOG_PAYLOAD LOG_DESC LOG_COMMIT HOME_INSTALL LOG_CLEAR DIRECT_HOME RECOVERY_HOME RECOVERY_CLEAR'.split()
assert len(events)==15 and len(writes)==12
for i,e in enumerate(events[1:13]):
    assert e['phase']==phases[i%9] and e['txn_id']==(42 if i%9 else 0)
print('12 writes, 9 phases and disk verified')
PY
