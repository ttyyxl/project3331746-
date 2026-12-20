set -euxo pipefail
out=$1
mkdir "$out"
git archive 0703ffb Makefile arch include kernel mm drivers tools/mkfs | tar xf - -C "$out"
make -C "$out" MODE=fs all
(cd "$out" && python3 -B tools/mkfs/mkfs.py && cp base.img disposable.img)
check_disk() {
    local rc=0
    python3 -B build/a4/tools/fsck/main.py --image "$out/$1.img" --json "$out/$1.json" || rc=$?
    echo "fsck $1 exit $rc"
    cat "$out/$1.json"
}
check_disk base
python3 -B - "$out" <<'PY'
import sys,time,json,subprocess as sp
from pathlib import Path
out=Path(sys.argv[1])
serial=out/'serial.txt'
cmd=['qemu-system-riscv64','-machine','virt','-bios','default','-m','128M','-smp','1',
     '-display','none','-serial','file:'+str(serial),'-qmp','stdio','-kernel',str(out/'build/fs/kernel.elf'),
     '-global','virtio-mmio.force-legacy=false','-drive',f'file={out}/disposable.img,if=none,format=raw,id=hd0,cache=writethrough',
     '-device','virtio-blk-device,drive=hd0']
print(cmd,flush=True)
with (out/'qmp.txt').open('xb') as log, sp.Popen(cmd,stdin=sp.PIPE,stdout=log) as q:
    try:
        deadline=time.monotonic()+30
        while q.poll() is None and time.monotonic()<deadline:
            if serial.exists() and b'Early platform interfaces: OK' in serial.read_bytes():
                break
            time.sleep(.05)
        else:
            raise SystemExit('no terminal event')
        q.communicate(b'{"execute":"qmp_capabilities"}\n{"execute":"quit"}\n',timeout=4)
    finally:
        if q.poll() is None:
            q.kill()
            q.wait()
        print('QEMU exit',q.returncode)
assert q.returncode==0
assert any(json.loads(x).get('data',{}).get('reason')=='host-qmp-quit'
           for x in (out/'qmp.txt').read_text().splitlines())
PY
check_disk disposable
grep -a 'PASS: journal replay' "$out/serial.txt"
grep -a 'PASS: journal 恢复后 replay' "$out/serial.txt"
! grep -aE 'FAIL:|panic:' "$out/serial.txt" || exit 1
