"""S-mode real-MM lifecycle, explicitly excluding user return."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
from runner import capture


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--a2-root", type=Path, required=True)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    out = args.out.resolve()
    out.relative_to(root / "build")
    out.mkdir(parents=True, exist_ok=False)
    elf = out / "life.elf"
    result = {"status": "FAIL", "U_mode": "BLOCKED_BY_A", "commands": []}

    def run(name, argv):
        result["commands"].append(argv)
        with (out / name).open("xb") as log:
            subprocess.run(argv, cwd=root, stdout=log, stderr=subprocess.STDOUT,
                           timeout=150, check=True)
        return (out / name).read_text(errors="replace")

    try:
        run("build.log", ["make", "-B", "-C", "tests", "phase2-life",
                          "OUT=" + str(out), "A2_ROOT=" + str(args.a2_root.resolve())])
        result["sha256"] = hashlib.sha256(elf.read_bytes()).hexdigest()
        nm = ["riscv64-unknown-elf-nm"]
        if run("undefined.log", nm + ["-u", str(elf)]).strip():
            raise RuntimeError("unresolved symbols")
        symbols = {line.split()[-1] for line in run("symbols.log", nm + [str(elf)]).splitlines() if line.strip()}
        required = {"as_clone", "as_destroy", "copyin", "copyout", "page_alloc",
                    "page_free", "proc_fork", "proc_wait", "proc_exit", "proc_tick",
                    "proc_preempt_if_needed", "proc_user_timer_return", "syscall_dispatch", "arch_context_switch",
                    "__wrap_arch_user_return"}
        if required - symbols:
            raise RuntimeError("missing symbols: " + str(required - symbols))
        argv = ["qemu-system-riscv64", "-machine", "virt", "-bios", "default",
                "-m", "128M", "-smp", "1", "-nographic", "-kernel", str(elf)]
        result["commands"].append(argv)
        log = out / "serial.log"
        final = "B_PHASE2_LIFECYCLE: PASS"
        result["qemu"] = capture(argv, root, log, 40, final, "PANIC:")
        serial = log.read_text(errors="replace")
        markers = ["B_RV64_SLICE_POLICY: OK", "B_RV64_REAL_MM_WAIT: OK", final]
        if (result["qemu"]["status"] != "MATCH" or "PANIC:" in serial or
                not all(m in serial for m in markers)):
            raise RuntimeError("incomplete lifecycle evidence")
        result["status"] = "PASS"
        print(final)
    finally:
        (out / "summary.json").write_text(json.dumps(result, indent=2) + "\n")


if __name__ == "__main__":
    main()
