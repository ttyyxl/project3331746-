"""Build isolated B/A integration probes from the pinned A source and B checkout."""
import argparse
import base64
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import time
import zlib

A = "6f8be8c2ba958791620041a1476f035f98288d82"
B_FILES = [
    "Makefile", "kernel/init.c", "kernel/main.c", "kernel/sync.c",
    "kernel/sync_internal.h", "kernel/boot_p4.c", "kernel/boot_p4.h",
    "kernel/block_runtime_b.c", "kernel/proc.c", "kernel/proc_internal.h",
    "kernel/mutex.c", "tests/b47.mk", "tests/b47_runtime.c",
    "tests/b47_events.c",
]
A_FILES = [
    "drivers/virtio_blk.c", "drivers/virtio_internal.h", "drivers/boot_config.c",
    "drivers/trace.c", "drivers/trace_codec.c", "include/kernel/block.h",
    "include/kernel/boot_config.h", "include/kernel/boot_gate.h",
    "include/kernel/trace.h", "include/kernel/trace_codec.h", "kernel/boot_gate.c",
]


def run(cmd, log):
    with log.open("wb") as f:
        f.write((json.dumps(cmd) + "\n").encode())
        f.flush()
        rc = subprocess.run(cmd, stdout=f, stderr=subprocess.STDOUT).returncode
        f.write(("\nexit_code=" + str(rc) + "\n").encode())
    if rc:
        raise RuntimeError(f"command failed ({rc}): {log}")


def archive(repo, rev, paths, dest):
    cmd = ["git", "-C", str(repo), "archive", rev, *paths]
    with subprocess.Popen(cmd, stdout=subprocess.PIPE) as p:
        subprocess.run(["tar", "xf", "-", "-C", str(dest)], stdin=p.stdout, check=True)
        p.stdout.close()
        if p.wait():
            raise RuntimeError("git archive failed")


def boot(out, kernel, marker, cfg=None, disk=None):
    out.mkdir()
    serial = out / "serial.log"
    cmd = ["qemu-system-riscv64", "-machine", "virt", "-bios", "default",
           "-m", "128M", "-smp", "1", "-display", "none", "-serial",
           f"file:{serial}", "-qmp", "stdio", "-global", "virtio-mmio.force-legacy=false",
           "-kernel", str(kernel)]
    if cfg:
        for key, value in cfg.items():
            cmd += ["-fw_cfg", f"name=opt/litheos/{key},string={value}"]
    if disk:
        cmd += ["-drive", f"file={disk},format=raw,if=none,id=d0",
                "-device", "virtio-blk-device,drive=d0"]
    (out / "command.json").write_text(json.dumps(cmd, indent=2) + "\n")
    with (out / "qmp.log").open("wb") as f:
        q = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=f, stderr=subprocess.STDOUT)
        try:
            deadline = time.monotonic() + 35
            while q.poll() is None and time.monotonic() < deadline:
                s = serial.read_text(errors="replace") if serial.exists() else ""
                if marker in s.splitlines():
                    break
                if "PANIC:" in s or "KERNEL TRAP" in s:
                    raise RuntimeError(f"guest failed: {out}")
                time.sleep(.05)
            else:
                raise RuntimeError(f"guest did not reach {marker}: {out}")
            q.communicate(b'{"execute":"qmp_capabilities"}\n{"execute":"quit"}\n', timeout=5)
        finally:
            if q.poll() is None:
                q.kill()
                q.wait()
            (out / "exit.txt").write_text(f"qemu_exit={q.returncode}\n")
    messages = [json.loads(line) for line in (out / "qmp.log").read_text().splitlines()]
    assert q.returncode == 0 and sum("return" in m for m in messages) == 2
    assert any(m.get("data", {}).get("reason") == "host-qmp-quit" for m in messages)
    return serial.read_text()


def events(text):
    return [json.loads(line[len("@@LITHE1 "):]) for line in text.splitlines()
            if line.startswith("@@LITHE1 ")]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("output", type=Path, help="new directory outside the repository")
    args = ap.parse_args()
    repo = Path(__file__).resolve().parents[1]
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=False)
    tree = out / "tree"
    tree.mkdir()
    rev = subprocess.check_output(["git", "-C", str(repo), "rev-parse", "HEAD"], text=True).strip()
    archive(repo, rev, [], tree)
    archive(repo, A, A_FILES, tree)
    for name in B_FILES:
        shutil.copyfile(repo / name, tree / name)
    manifest = {"A": A, "B_base": rev, "files": {
        name: hashlib.sha256((tree / name).read_bytes()).hexdigest()
        for name in B_FILES + A_FILES}}
    (out / "sources.json").write_text(json.dumps(manifest, indent=2) + "\n")
    run(["sh", "-c", "uname -a; gcc --version; riscv64-unknown-elf-gcc --version; qemu-system-riscv64 --version"],
        out / "environment.log")
    host = out / "events-host"
    run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-I" + str(tree / "include"),
         str(tree / "tests/b47_events.c"), str(tree / "kernel/workload.c"), "-o", str(host)],
        out / "build-host.log")
    for mode in ("workload", "recovery"):
        run([str(host), mode], out / ("host-" + mode + ".log"))
    host.unlink()
    print("host event boundaries: PASS, 2 processes", flush=True)
    for fault in ("none", "timeout", "bad-id"):
        build = f"build/b47-{fault}"
        cmd = ["make", "-C", str(tree), "-f", "Makefile", "-f", "tests/b47.mk",
               "MODE=phase3", "B_A_P4=1", "B47_RUNTIME=1", f"B47_FAULT={fault}",
               f"BUILD={build}", f"B_TRACE_REV={rev}", "all"]
        run(cmd, out / f"build-{fault}.log")
        disk = out / f"{fault}.img"
        with disk.open("xb") as f:
            f.truncate(16 * 1024 * 1024)
        s = boot(out / fault, tree / build / "kernel.elf", "B47_RUNTIME: PASS", disk=disk)
        ev = events(s)
        assert [e["seq"] for e in ev] == list(range(1, len(ev) + 1))
        assert ev[0]["event"] == "BOOT" and ev[-1]["event"] == "TRACE_END"
        assert ev[-1]["event_count"] == len(ev)
        writes = [e for e in ev if e["event"] == "WRITE_OK"]
        if fault == "none":
            assert len(writes) == 8 and len(ev) == 18
            image = bytearray(16 * 1024 * 1024)
            for e in writes:
                data = base64.b64decode(e["data_b64"], validate=True)
                assert len(data) == 512 and f"{zlib.crc32(data):08x}" == e["data_crc32"]
                pos = e["block"] * 512
                image[pos:pos + 512] = data
            assert image == disk.read_bytes()
        else:
            assert not writes and sum(e["event"] == "WRITE_ERROR" for e in ev) == 1
        disk.unlink()
        print(f"runtime {fault}: PASS, qemu exit 0, {len(ev)} events", flush=True)
    for workload in (False, True):
        build = "build/b47-boot-" + str(int(workload))
        cmd = ["make", "-C", str(tree), "MODE=phase3", "B_A_P4=1",
               f"BUILD={build}", f"B_TRACE_REV={rev}"]
        if workload:
            cmd += ["B_WORKLOAD=runtime"]
        run(cmd + ["all"], out / f"build-boot-{int(workload)}.log")
        cases = [("default", None)]
        base = dict(run_id="b47", boot_id="boot-1", mode="workload", scenario="create", journal="log")
        if workload:
            cases += [("workload", base), ("recovery", dict(base, mode="recovery-only")),
                      ("invalid", dict(base, mode="invalid")),
                      ("partial", {k: v for k, v in base.items() if k != "journal"})]
        for name, cfg in cases:
            s = boot(out / f"boot-{int(workload)}-{name}", tree / build / "kernel.elf",
                     "B P4 boot stopped before scheduler", cfg=cfg)
            assert "Init: embedded ELF published" not in s and "H2: starting scheduler" not in s
            ev = events(s)
            if name in ("invalid", "partial"):
                assert not ev
            else:
                assert [e["event"] for e in ev] == ["BOOT", "TRACE_END"]
            print(f"boot {workload}/{name}: PASS, qemu exit 0", flush=True)
    shutil.rmtree(tree / "build")


if __name__ == "__main__":
    main()
