"""V1 serial capture and independent disk prefixes."""
import base64
import hashlib
import json
import platform
import re
import shutil
import subprocess as sp
import time
import uuid
import zlib
from pathlib import Path

PREFIX = b'@@LITHE1 '
SIZE = 512 * 32768


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def save(path, obj):
    with path.open('x') as f:
        json.dump(obj, f, indent=2)
        f.write('\n')


def load(path):
    return json.loads(path.read_bytes())


def check(condition, detail):
    if not condition:
        raise ValueError(detail)


def parse(path, identity=None, disk_version=1):
    events, writes = [], []
    with path.open('rb') as stream:
        for line in stream:
            if not line.startswith(PREFIX):
                check(PREFIX not in line, 'interleaved trace')
                continue
            check(line.endswith(b'\n') and len(line.rstrip(b'\r\n')) <= 1536, 'framing')
            e = json.loads(line[len(PREFIX):])
            kind = e['event']
            ids = e['run_id'], e['boot_id']
            identity = identity or ids
            check(ids == identity and all(isinstance(x, str) and x for x in ids), 'identity')
            check(e['schema'] == 1 and e['seq'] == len(events)+1, 'sequence')
            check((kind == 'BOOT') == (not events), 'boot order')
            check(not events or events[-1]['event'] != 'TRACE_END', 'after end')
            events.append(e)
            if kind == 'BOOT':
                check(e['trace_version'] == 1 and e['disk_version'] == disk_version and
                      e['git_commit'] and e['profile'] == 'model-ordered-512', 'version')
            elif kind == 'WRITE_OK':
                block = e['block']
                data = base64.b64decode(e['data_b64'], validate=True)
                check(type(block) is int and 0 <= block < 32768, 'block')
                check(e['write_index'] == len(writes)+1 and e['length'] == len(data) == 512
                      and len(e['data_b64']) == 684, 'write')
                check(e['data_crc32'].lower() == f'{zlib.crc32(data):08x}', 'crc')
                check(e['phase'] in ('NONE LOG_PAYLOAD LOG_DESC LOG_COMMIT HOME_INSTALL '
                                     'LOG_CLEAR DIRECT_HOME RECOVERY_HOME RECOVERY_CLEAR').split()
                      and type(e['txn_id']) is int, 'context')
                writes.append((block, data))
            elif kind == 'TRACE_END':
                check(e['event_count'] == len(events) and
                      e['success_write_count'] == len(writes), 'counts')
            else:
                check(kind in ('MODEL_FENCE FLUSH_OK OP_BEGIN OP_END TX_BEGIN TX_COMMITTED '
                               'TX_ABORT TX_CLEAN RECOVERY_BEGIN RECOVERY_END').split(), kind)
                if kind in ('MODEL_FENCE','FLUSH_OK','OP_END','TX_COMMITTED','TX_CLEAN','RECOVERY_END'):
                    check(e['after_write_index'] == len(writes), 'write boundary')
    check(events and events[-1]['event'] == 'TRACE_END', 'incomplete')
    return events, writes


def prefixes(base, trace, out, expected, disk_version=1):
    check(base.stat().st_size == SIZE and sha(base) == expected, 'base mismatch')
    events, writes = parse(trace, disk_version=disk_version)
    out.mkdir(parents=True)
    hashes = []
    disk = bytearray(base.read_bytes())
    for k in range(len(writes)+1):
        if k:
            block, data = writes[k-1]
            disk[block*512:block*512+512] = data
        image = out / f'cut-{k}.img'
        image.write_bytes(disk)
        hashes.append(sha(image))
    shutil.copyfile(trace, out/'trace.txt')
    save(out/'cuts.json', dict(base_image_sha256=expected, images=hashes,
                               trace_sha256=sha(trace), boot=events[0]))


def version(*args):
    return sp.check_output(args, text=True, timeout=5).splitlines()[0]


def boot(folder, kernel, image, mode, scenario, workload, action, run):
    bid = uuid.uuid4().hex
    cmd = ['qemu-system-riscv64','-machine','virt','-global','virtio-mmio.force-legacy=false',
           '-bios','default','-m','128M','-smp','1','-nographic','-monitor','none',
           '-kernel',str(kernel),'-drive',f'file={image},if=none,format=raw,id=d,cache=writethrough',
           '-device','virtio-blk-device,drive=d']
    for key, value in dict(run_id=run, boot_id=bid, mode=action, scenario=scenario,
                           journal=mode).items():
        config = folder/key
        config.write_text(value)
        cmd.extend(['-fw_cfg',f'name=opt/litheos/{key},file={config}'])
    manifest = dict(schema=1, run_id=run, boot_id=bid, git_commit=version('git','rev-parse','HEAD'),
                    kernel_sha256=sha(kernel), base_image_sha256=sha(image), disk_version=0 if scenario=='block-probe' else 1,
                    trace_version=1, profile='model-ordered-512', qemu_args=cmd,
                    qemu_version=version(cmd[0],'--version'), opensbi_version='unknown',
                    toolchain=version('riscv64-unknown-elf-gcc','--version'), seed=0,
                    workload_sha256=workload, boot_timeout=30, case_timeout=120,
                    utc=time.strftime('%FT%TZ',time.gmtime()), host=platform.platform(),
                    mode=mode, trace_enabled=True, action=action, scenario=scenario)
    save(folder/'launch.json',manifest)
    trace = folder/'trace.txt'
    with trace.open('xb') as log:
        p = sp.Popen(cmd, stdout=log, stderr=sp.STDOUT, stdin=sp.DEVNULL)
        try:
            deadline = time.monotonic()+30
            with trace.open('rb') as reader:
                pending = b''
                while True:
                    lines = (pending+reader.read()).split(b'\n')
                    pending = lines.pop()
                    if any(line.startswith(PREFIX) and b'"TRACE_END"' in line for line in lines):
                        break
                    if p.poll() is not None:
                        break
                    if time.monotonic() > deadline:
                        raise TimeoutError('boot')
                    time.sleep(.02)
        finally:
            p.terminate()
            try:
                p.wait(3)
            except sp.TimeoutExpired:
                p.kill()
                p.wait()
            match = re.search(rb'OpenSBI [^\r\n]+',trace.read_bytes())
            manifest.update(qemu_exit=p.returncode, opensbi_version=match[0].decode() if match else 'unknown')
            save(folder/'manifest.json',manifest)
    events, writes = parse(trace,(run,bid),manifest['disk_version'])
    check(p.returncode in (0,-15), 'qemu exit')
    return events, writes
