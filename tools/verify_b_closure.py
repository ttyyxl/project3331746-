"""Run in Ubuntu after applying overlay. Never reuse an evidence directory."""
from pathlib import Path
import argparse
import os
import hashlib, re, shutil, subprocess as sp, tempfile

root = Path(__file__).resolve().parents[1]
os.environ["B_MM_REPO"] = str(root)
parser = argparse.ArgumentParser(description="B standalone verification (no mounted BC disk)")
parser.add_argument("--out-parent", type=Path, default=root / "build")
args = parser.parse_args()
args.out_parent.mkdir(exist_ok=True, parents=True)
out = Path(tempfile.mkdtemp(prefix="b-closure-", dir=args.out_parent.resolve()))
print(out, flush=True)
work = out / "source"
work.mkdir()
for d in ("arch","drivers","include","kernel","mm","tests","tools","user"):
    shutil.copytree(root/d, work/d, ignore=shutil.ignore_patterns("__pycache__","*.pyc"))
for f in ("Makefile","mkfs.py"):
    shutil.copy2(root/f, work/f)
(work/"build").mkdir()
failures = []

def run(log, args):
    with (out/log).open("xb") as stream:
        print("+", *args, flush=True)
        try:
            result = sp.run(args, cwd=work, stdout=stream, stderr=sp.STDOUT, timeout=300)
        except (OSError, sp.TimeoutExpired) as exc:
            stream.write(str(exc).encode())
            failures.append(log)
            return ""
        (out/(log+".exit")).write_text(str(result.returncode))
    if result.returncode:
        failures.append(log)
    return (out/log).read_text(errors="replace")

def boot(tag, kernel, markers):
    path = out/(tag+".serial.log")
    from b_serial import drive
    path.touch(exist_ok=False)
    args = ["qemu-system-riscv64","-machine","virt","-bios","default","-m","128M",
            "-smp","1","-display","none","-monitor","stdio","-serial","file:"+str(path),
            "-kernel",str(kernel)]
    if not drive(args,work,path,out/(tag+".json"),markers):
        failures.append(tag+" serial")

for tool, version in [("riscv64-unknown-elf-gcc","10.2.0"),("qemu-system-riscv64","6.2.0"),("make","")]:
    if version not in run(tool+".version",[tool,"--version"]):
        failures.append(tool+" version mismatch")
release = Path("/etc/os-release")
if not release.exists() or "Ubuntu 22.04.5" not in release.read_text():
    failures.append("requires Ubuntu 22.04.5")
host = run("host.log",["python3","-B","-m","unittest","discover","-s","tests","-p","test_*.py","-v"])
if "skipped=" in host:
    failures.append("skipped host tests")
run("user.log",["make","-B","-C","user","all","check"])
markers = ["P3-02: init exit status=7; user syscall probe PASS",
           "P3-03-B01: user process runtime PASS",
           "P3-03-B02: multi-process scheduling stress PASS",
           "P3-03-B03: process capacity and orphan reaping PASS",
           "P3-03-B07: meminfo syscall PASS",
           "P3-03-B09: process snapshot accounting PASS",
           "B user_bytes: heap fork zombie orphan PASS"]
for mode, tag, extra, required in [
        ("normal","normal",[],["Init: user exit status 7", *markers[:5]]),
        ("phase3","phase3",[],markers+["Phase3: INIT retired"]),
        ("phase3","phase3-verify",["B_VERIFY=1"],markers+[
         "B verify: INIT reclaimed and shell returned","B verify: mutex pipe and post-reap PASS",
         "P3-03-B10: B-owned production runtime closure PASS"]),
        ("exec-probe","exec-probe",[],["B user_bytes: exec rollback and replacement PASS","Exec probe: argv and fresh BSS validation PASS","Exec probe: timer after replacement PASS","Exec probe: four successful replacements and page recovery PASS","B user_bytes: allocator exhaustion rollback PASS","B user_bytes: fork sbrk exec exit wait recovery PASS","H2: exec probe PASS"])]:
    run(tag+".gcc.log",["make","-B","MODE="+mode,*extra])
    folder = work/"build"/tag
    kernel = folder/"kernel.elf"
    if not kernel.exists() or tag+".gcc.log" in failures:
        failures.append(tag+" missing kernel or build error")
        continue
    for elf in [kernel,folder/"init.elf"]+([work/"build/user/sh.elf"] if tag=="phase3" else []):
        hdr = run(tag+"-"+elf.name+".txt",["riscv64-unknown-elf-readelf","-h","-l",str(elf)])
        if "ELF64" not in hdr or "RISC-V" not in hdr:
            failures.append(str(elf))
    if run(tag+".undefined",["riscv64-unknown-elf-nm","-u",str(kernel)]).strip():
        failures.append(tag+" unresolved symbols")
    symbols = run(tag+".nm",["riscv64-unknown-elf-nm",str(kernel)])
    for name in ("as_user_bytes","mutex_lock","mutex_unlock","pipe_core_create","pipe_read","pipe_write","pipe_end_close"):
        if not re.search(r" [Tt] "+name+r"$",symbols,re.M):
            failures.append(tag+" "+name)
    if (" b_after_reap" in symbols) != (tag=="phase3-verify"):
        failures.append(tag+" unexpected verification linkage")
    boot(tag,kernel,required)
(out/"result.txt").write_text(repr(failures) if failures else "all checks passed\n")
with (out/"SHA256SUMS").open("x") as fp:
    for f in sorted(out.rglob("*")):
        if f.is_file() and f.name!="SHA256SUMS":
            print(hashlib.sha256(f.read_bytes()).hexdigest(),f.relative_to(out),file=fp)
print(out, failures)
raise SystemExit(bool(failures))
