"""Real UART raw input, multi-stage pipelines and live memory reporting."""
import argparse
import json
from pathlib import Path
import shutil
from b49_shell import boot
from b47_verify import run
def main():
    p=argparse.ArgumentParser()
    p.add_argument("--build",type=Path,required=True)
    p.add_argument("--out",type=Path,required=True)
    a=p.parse_args()
    out=a.out.resolve()
    out.mkdir()
    base=a.build.resolve()
    disk=out/"disk.img"
    shutil.copyfile(base/"shell.img",disk)
    boot(base/"tree/build/phase3-v1-a-p4-shell/kernel.elf",disk,out/"uart",
         b"echo B411_RAWX\b_OK\r\n"
         b"echo B411_DELX\x7f_OK\n"
         b"echo pipeline | cat | cat | wc\n"
         b"echo B411_FILE > /note\ncat < /note | cat | wc\nps\n"
         b"echo B49_DONE\n",
         (b"B411_RAW_OK\n",b"B411_DEL_OK\n",b"1 1 9\n",b"1 1 10\n",
          b"USER_BYTES",b"B49_DONE\n"))
    raw=(out/"uart/serial.log").read_text()
    rows=[s.split() for s in raw.splitlines() if len(s.split())==5 and s.split()[0].isdigit()]
    assert rows and any(int(s[3])>0 for s in rows)
    run(["python3","-B",str(base/"tree/tools/fsck/main.py"),"--image",str(disk),
         "--json",str(out/"fsck.json")],out/"fsck.log")
    (out/"summary.json").write_text(json.dumps(dict(status="PASS",processes=rows,
        raw_input=True,multi_stage_pipe=True),indent=2)+"\n")
    print("B411_SHELL: PASS raw UART, multiple pipe stages, mapped user bytes")
if __name__=="__main__":
    main()
