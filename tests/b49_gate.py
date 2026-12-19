"""Check recovery-only mount success and corrupt-log rejection on real disks."""
import argparse
import base64
import hashlib
import json
from pathlib import Path
import sys
import uuid

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools/crash"))
from core import boot, verify_disk, check


def main():
    p = argparse.ArgumentParser()
    for name in ("base", "kernel", "out"):
        p.add_argument("--"+name, type=Path, required=True)
    a = p.parse_args()
    out = a.out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    base = a.base.read_bytes()
    def run(name, image, action, mode):
        folder = out/name
        folder.mkdir()
        disk = folder/"disk.img"
        disk.write_bytes(image)
        events, writes = boot(folder, a.kernel.resolve(), disk, mode, "mkdir",
                              "b49-gate", action, uuid.uuid4().hex)
        original = folder/"original.img"
        original.write_bytes(image)
        verify_disk(original, writes, disk)
        return folder, disk, events, writes
    folder, _, events, _ = run("workload", base, "workload", "log")
    commits = [e for e in events if e.get("phase") == "LOG_COMMIT" and e["event"] == "WRITE_OK"]
    check(len(commits) == 1, "missing commit")
    cut = bytearray(base)
    for e in events:
        if e["event"] == "WRITE_OK":
            block = e["block"]
            cut[block*512:(block+1)*512] = base64.b64decode(e["data_b64"])
        if e is commits[0]: break
    final = (folder/"disk.img").read_bytes()
    for name, image, policy in (("clean", base, "log"), ("commit", cut, "log"),
                                ("commit-no-log", cut, "no-log")):
        f, disk, ev, writes = run(name, image, "recovery-only", policy)
        text = (f/"trace.txt").read_text()
        check("Init: embedded ELF published" not in text, "INIT published")
        check("B P4 recovery-only complete before scheduler" in text, "missing completion")
        end = [e for e in ev if e["event"] == "RECOVERY_END"]
        check(len(end) == 1 and end[0]["result"] == 0, "mount recovery failed")
        check(disk.read_bytes() == (base if name == "clean" else final), "wrong final image")
    corrupt = bytearray(cut)
    corrupt[4*512+23] ^= 0x80
    for policy in ("log", "no-log"):
        f, disk, ev, writes = run("corrupt-"+policy, corrupt, "recovery-only", policy)
        end = [e for e in ev if e["event"] == "RECOVERY_END"]
        check(len(end) == 1 and end[0]["result"] < 0 and not writes, "corrupt log accepted")
        check(disk.read_bytes() == corrupt, "corrupt disk modified")
        check("Init: embedded ELF published" not in (f/"trace.txt").read_text(), "INIT published")
    summary = dict(status="PASS", recovery_cases=5, corrupt_rejected=2,
                   final_sha256=hashlib.sha256(final).hexdigest())
    (out/"summary.json").write_text(json.dumps(summary, indent=2)+"\n")
    # Images can be reconstructed from base and the workload trace.
    for image in out.rglob("*.img"): image.unlink()
    print("B49_GATE: PASS, 5 recovery boots, 2 corrupt rejections, no INIT")


if __name__ == "__main__":
    main()
