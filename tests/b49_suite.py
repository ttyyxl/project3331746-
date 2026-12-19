"""Run the six real workload matrices and validate all reported denominators."""
import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor, as_completed
import json
from pathlib import Path
import subprocess
import sys

NAMES = ("mkdir", "create", "append", "overwrite", "unlink", "reuse")


def load(path):
    return json.loads(path.read_text())


def main():
    p = argparse.ArgumentParser()
    for name in ("base", "kernel", "fsck", "out"):
        p.add_argument("--"+name, type=Path, required=True)
    p.add_argument("--jobs", type=int, default=3)
    a = p.parse_args()
    out = a.out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    tools = Path(__file__).resolve().parents[1]/"tools/crash"
    spec = out/"spec"
    subprocess.run([sys.executable, "-B", str(tools/"scenarios.py"),
                    "--base", str(a.base.resolve()), "--out", str(spec)], check=True)
    def run(name):
        cmd = [sys.executable, "-B", str(tools/"suite.py"), "--base", str(a.base.resolve()),
               "--kernel", str(a.kernel.resolve()), "--fsck", str(a.fsck.resolve()),
               "--spec", str(spec), "--out", str(out/name), "--names", name]
        (out/(name+".command.json")).write_text(json.dumps(cmd, indent=2)+"\n")
        with (out/(name+".log")).open("wb") as log:
            code = subprocess.run(cmd, stdout=log, stderr=subprocess.STDOUT).returncode
        folder = out/name
        steps = load(folder/"suite.json")
        for step, status in steps.items():
            if status and not (step == f"no-log/{name}/run" and status == 1):
                raise RuntimeError(f"{name}: {step} exit {status}")
        counts = {}
        for mode in ("log", "no-log"):
            root = folder/mode/name
            serial = (root/"capture/trace.txt").read_bytes()
            if b"B P4 workload exited successfully" not in serial or b"B P4 workload failed" in serial:
                raise RuntimeError(f"{name}: failed {mode} workload")
            results = list((root/"results").rglob("result.json"))
            expected = load(root/"results/manifest.json")["requested"]
            records = [load(r) for r in results]
            writes = load(root/"capture/metrics.json")["raw_block_writes"]
            if expected != writes + 1 or sorted(r["cut_index"] for r in records) != list(range(expected)):
                raise RuntimeError(f"{name}: incomplete {mode}")
            counts[mode] = dict(Counter(r["status"] for r in records))
            allowed = {"PASS"} if mode == "log" else {"PASS", "STRUCT_FAIL", "SEMANTIC_FAIL"}
            if any(r["status"] not in allowed or r["recovery_exit"] != 0 for r in records):
                raise RuntimeError(f"{name}: invalid {mode} results")
            counts[mode+"_qemu_exits"] = dict(Counter(r["recovery_exit"] for r in records))
        control_exit = int(set(counts["no-log"]) != {"PASS"})
        if code != control_exit or steps[f"no-log/{name}/run"] != control_exit:
            raise RuntimeError(f"{name}: inconsistent suite exit {code}")
        second = list((folder/"log"/name/"second").rglob("result.json"))
        records = [load(r) for r in second]
        totals = load(folder/"log"/name/"second/second.json")
        primary = load(folder/"log"/name/"results/manifest.json")["requested"]
        if (totals["original"] != primary or totals["participating"] != primary or
                totals["blocked"] or totals["prefixes"] != len(records) or
                totals["executed"] != len(records) or totals["matched"] != len(records)):
            raise RuntimeError(f"{name}: incomplete second recovery")
        if not records or any(r["status"] != "PASS" or not r.get("idempotent") or
                              r["recovery_exit"] != 0 for r in records):
            raise RuntimeError(f"{name}: second recovery failed")
        counts["second"] = dict(Counter(r["status"] for r in records))
        counts["second_qemu_exits"] = dict(Counter(r["recovery_exit"] for r in records))
        counts["suite_exit"] = code
        return name, counts
    results, errors = {}, {}
    with ThreadPoolExecutor(max_workers=a.jobs) as pool:
        futures = {pool.submit(run, n): n for n in NAMES}
        for future in as_completed(futures):
            name = futures[future]
            try:
                name, counts = future.result()
                results[name] = counts
                print(name, json.dumps(counts), flush=True)
            except Exception as exc:
                errors[name] = str(exc)
                print(name, "FAIL", exc, flush=True)
    (out/"summary.json").write_text(json.dumps(dict(results=results, errors=errors), indent=2)+"\n")
    if errors: raise SystemExit(1)


if __name__ == "__main__":
    main()
