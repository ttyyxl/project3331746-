"""Audit actual A/C headers and run a B-owned Console/cwd integration probe."""
import argparse
import base64
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
from b47_verify import A_FILES, B_FILES, archive, boot, events, run

C = "aaef53045050460616314f94d01199317ecbcdbb"
C_FILES = [
    "kernel/fs.c", "kernel/buf.c", "kernel/journal.c", "kernel/console.c",
    "kernel/uart_rx.c",
    "include/kernel/fs.h", "include/kernel/buf.h", "include/kernel/journal.h",
    "include/kernel/console.h", "include/kernel/uart_rx.h", "include/shared/fs_disk.h",
    "tools/mkfs/mkfs.py",
]
B48_FILES = ["kernel/fd.c", "include/kernel/fd.h", "kernel/proc.c",
             "kernel/proc_internal.h", "kernel/mutex.c", "kernel/fs_mount_b.c",
             "kernel/fs_mount_b.h", "kernel/console_io_b.c", "kernel/console_io_b.h",
             "kernel/syscall.c", "tests/b_contract/kernel/fs.h", "tests/b_contract/kernel/console.h",
             "tests/b48.mk", "tests/b48_console.c"]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("output", type=Path)
    out = ap.parse_args().output.resolve()
    out.mkdir(parents=True, exist_ok=False)
    repo = Path(__file__).resolve().parents[1]
    tree = out / "tree"
    tree.mkdir()
    rev = subprocess.check_output(["git", "-C", str(repo), "rev-parse", "HEAD"], text=True).strip()
    archive(repo, rev, [], tree)
    archive(repo, "6f8be8c2ba958791620041a1476f035f98288d82", A_FILES, tree)
    archive(repo, C, C_FILES, tree)
    archive(repo, "6f8be8c2ba958791620041a1476f035f98288d82", ["tools/fsck"], tree)
    sys.path.insert(0, str(repo / "tools/crash"))
    from core import parse
    from batch import recovery
    def config(boot_id, mode="recovery-only"):
        return dict(run_id="b48", boot_id=boot_id, mode=mode, scenario="mkdir", journal="log")
    for name in set(B_FILES + B48_FILES):
        shutil.copyfile(repo / name, tree / name)
    (out / "baseline.json").write_text(json.dumps(dict(B=rev, C=C, A="6f8be8c2ba958791620041a1476f035f98288d82"), indent=2) + "\n")
    # Compile B consumers against real C declarations. Failure is recorded for review.
    cmd = ["make", "-C", str(tree), "MODE=phase3", "B_A_P4=1", "B_FS_V1=1",
           "B_WORKLOAD=runtime", f"B_TRACE_REV={rev}", "all"]
    with (out / "actual-api-build.log").open("wb") as f:
        f.write((json.dumps(cmd) + "\n").encode()); f.flush()
        rc = subprocess.run(cmd, stdout=f, stderr=subprocess.STDOUT).returncode
        f.write(f"\nexit_code={rc}\n".encode())
    diagnostics = (out / "actual-api-build.log").read_text()
    if rc == 0 or "too many arguments to function 'fs_open'" not in diagnostics or "file_getdents" not in diagnostics:
        raise RuntimeError("C API build result changed: reassess compatibility")
    print(f"actual C API build: expected incompatibility, exit {rc}", flush=True)
    run(["make", "-C", str(tree), "-f", "Makefile", "-f", "tests/b48.mk",
         "MODE=phase3", "B_A_P4=1", f"B_TRACE_REV={rev}",
         "BUILD=build/b48-console", "all"], out / "probe-build.log")
    image = out / "base.img"
    with (out / "mkfs.log").open("wb") as f:
        p = subprocess.run(["python3", "-B", str(tree / "tools/mkfs/mkfs.py")],
                           cwd=out, stdout=f, stderr=subprocess.STDOUT)
        f.write(f"exit_code={p.returncode}\n".encode())
        p.check_returncode()
    s = boot(out / "console", tree / "build/b48-console/kernel.elf", "B48_CONSOLE: PASS", cfg=config("console", "normal"), disk=image)
    ev = events(s)
    assert [e["event"] for e in ev] == ["BOOT", "RECOVERY_BEGIN", "RECOVERY_END", "TRACE_END"]
    assert ev[1]["commit_state"] == "empty" and ev[2]["result"] == 0
    print("C real mount and B console/cwd probe: PASS, QEMU exit 0", flush=True)
    txbuild = "build/b48-tx"
    run(["make", "-C", str(tree), "-f", "Makefile", "-f", "tests/b48.mk",
         "MODE=phase3", "B_A_P4=1", "B48_MAKE_TX=1", f"B_TRACE_REV={rev}",
         f"BUILD={txbuild}", "all"], out / "transaction-build.log")
    original = image.read_bytes()
    txdisk = out / "transaction.img"
    txdisk.write_bytes(original)
    txtext = boot(out / "transaction", tree / txbuild / "kernel.elf",
                  "B48_TRANSACTION: PASS", cfg=config("transaction", "workload"), disk=txdisk)
    txevents, _ = parse(out / "transaction/serial.log", ("b48", "transaction"))
    commits = [e for e in txevents if e["event"] == "WRITE_OK" and e["phase"] == "LOG_COMMIT"]
    assert len(commits) == 1
    def apply(data, records):
        result = bytearray(data)
        for e in records:
            if e["event"] == "WRITE_OK":
                block = base64.b64decode(e["data_b64"], validate=True)
                assert len(block) == 512
                result[e["block"]*512:e["block"]*512+512] = block
        return bytes(result)
    final = txdisk.read_bytes()
    assert apply(original, txevents) == final
    cut = apply(original, txevents[:txevents.index(commits[0])+1])
    recovery_disk = out / "recovery.img"
    recovery_disk.write_bytes(cut)
    kernel = tree / "build/b48-console/kernel.elf"
    recovered = boot(out / "recovery", kernel, "B48_CONSOLE: PASS", cfg=config("recovery"), disk=recovery_disk)
    revents, _ = parse(out / "recovery/serial.log", ("b48", "recovery"))
    recovery(revents)
    assert revents[1]["event"] == "RECOVERY_BEGIN" and revents[1]["commit_state"] == "valid"
    end = next(e for e in revents if e["event"] == "RECOVERY_END")
    writes = [e for e in revents if e["event"] == "WRITE_OK"]
    assert end["result"] == 0 and end["replayed_blocks"] == len(writes)-1
    assert writes[-1]["phase"] == "RECOVERY_CLEAR" and all(
        e["phase"] == "RECOVERY_HOME" for e in writes[:-1])
    assert apply(cut, revents) == recovery_disk.read_bytes() == final
    for k in range(len(writes)+1):
        recovery_disk.write_bytes(apply(cut, writes[:k]))
        text = boot(out / f"second-{k}", kernel, "B48_CONSOLE: PASS",
                    cfg=config(f"second-{k}"), disk=recovery_disk)
        second_events, _ = parse(out / f"second-{k}/serial.log", ("b48", f"second-{k}"))
        recovery(second_events)
        assert recovery_disk.read_bytes() == final
    run(["python3", "-B", str(tree / "tools/fsck/main.py"), "--image", str(recovery_disk),
         "--expect", str(tree / "tests/workloads/mkdir.expect.json"),
         "--json", str(out / "fsck.json")], out / "fsck.log")
    report = json.loads((out / "fsck.json").read_text())
    assert report["structural_ok"] is True and report["semantic_checked"] is True and report["semantic_ok"] is True
    (out / "recovery-summary.json").write_text(json.dumps(dict(
        transaction_writes=sum(e["event"] == "WRITE_OK" for e in txevents),
        recovery_writes=len(writes), second_prefixes=len(writes)+1,
        final_sha256=hashlib.sha256(final).hexdigest()), indent=2) + "\n")
    print(f"real C transaction/recovery: PASS; {len(writes)+1} second prefixes, QMP exit 0", flush=True)
    shutil.rmtree(tree / "build")
    for disk in (image, txdisk, recovery_disk):
        disk.unlink()


if __name__ == "__main__":
    main()
