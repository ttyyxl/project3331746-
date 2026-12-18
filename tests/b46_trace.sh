set -euxo pipefail
a=$1
out=$2
mkdir "$out"
cc -std=c11 -O2 -Wall -Wextra -Werror -ffunction-sections -Wl,--gc-sections -fsanitize=undefined -fno-sanitize-recover=all -DTRACE_HOST_TEST -Iinclude -I"$a/include" tests/b46_trace.c kernel/workload_a.c kernel/workload.c "$a/drivers/trace.c" "$a/drivers/trace_codec.c" -o "$out/events"
timeout 5 "$out/events" | tee "$out/trace.txt"
PYTHONPATH=tools/crash python3 -B - "$out/trace.txt" <<'PY'
from pathlib import Path
import sys
from core import parse
events,writes=parse(Path(sys.argv[1]),('fixture','host'),0)
assert [e['event'] for e in events]=='BOOT OP_BEGIN WRITE_OK OP_END OP_BEGIN OP_END TRACE_END'.split()
assert len(writes)==1
assert [(e['op_id'],e['after_write_index'],e['return_value']) for e in events if e['event']=='OP_END']==[(1,1,3),(2,1,-5)]
print('Synthetic shared cursor verified')
PY
