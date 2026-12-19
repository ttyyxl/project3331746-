"""Host-only negative tests for recovery trace validation."""
import base64
from copy import deepcopy
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools/crash"))
from batch import recovery

zero = base64.b64encode(bytes(512)).decode()
home = dict(event="WRITE_OK", phase="RECOVERY_HOME", block=60, txn_id=7)
clear = dict(event="WRITE_OK", phase="RECOVERY_CLEAR", block=2, txn_id=7, data_b64=zero)
fence = dict(event="MODEL_FENCE")
start = dict(event="RECOVERY_BEGIN", commit_state="valid")
end = dict(event="RECOVERY_END", result=0, replayed_blocks=1)
good = [dict(event="BOOT"), start, home, fence, clear, fence, end, dict(event="TRACE_END")]
assert recovery(good)["result"] == 0
empty = [dict(event="BOOT"), dict(event="RECOVERY_BEGIN", commit_state="empty"),
         dict(event="RECOVERY_END", result=0, replayed_blocks=0), dict(event="TRACE_END")]
assert recovery(empty)["result"] == 0
bad = []
for index, field, value in [(2, "txn_id", 8), (4, "txn_id", 0), (4, "block", 3),
                            (4, "data_b64", base64.b64encode(b"x"*512).decode()),
                            (6, "replayed_blocks", 2)]:
    case = deepcopy(good)
    case[index][field] = value
    bad.append(case)
bad += [good[:3]+good[4:], good[:4]+[fence]+good[4:],
        empty[:2]+[fence]+empty[2:]]
for case in bad:
    try:
        recovery(case)
    except ValueError:
        continue
    raise AssertionError("accepted invalid recovery")
print(f"B48_RECOVERY_HOST: PASS ({len(bad)} rejected, 2 accepted)")
