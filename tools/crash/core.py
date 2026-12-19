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
    return json.loads(path.read_bytes(),object_pairs_hook=unique)


def check(condition, detail):
    if not condition:
        raise ValueError(detail)


def unique(pairs):
    obj = dict(pairs)
    check(len(obj)==len(pairs),'duplicate key')
    return obj


def parse(path, identity=None, disk_version=1):
    events, writes = [], []
    fences = 0
    with path.open('rb') as stream:
        for line in stream:
            if not line.startswith(PREFIX):
                check(PREFIX not in line, 'interleaved trace')
                continue
            check(line.endswith(b'\n') and len(line.rstrip(b'\r\n')) <= 1536, 'framing')
            e = json.loads(line[len(PREFIX):],object_pairs_hook=unique)
            for key in ('schema','seq','write_index','length','txn_id','op_id','after_write_index',
                        'event_count','success_write_count','replayed_blocks','reserve','fence_index',
                        'disk_version','trace_version','result','return_value'):
                if key in e:
                    check(type(e[key]) is int and (key in ('result','return_value') or e[key]>=0),key)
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
                if kind in ('MODEL_FENCE','FLUSH_OK'):
                    fences += 1
                    check(kind=='MODEL_FENCE' and e['fence_index']==fences,'model fence')
                if kind in ('MODEL_FENCE','FLUSH_OK','OP_END','TX_COMMITTED','TX_CLEAN','RECOVERY_END'):
                    check(e['after_write_index'] == len(writes), 'write boundary')
    check(events and events[-1]['event'] == 'TRACE_END', 'incomplete')
    return events, writes


def write_image(path, data):
    """Keep every independent image for report audit without storing zero runs."""
    with path.open('xb') as out:
        for pos in range(0, len(data), 65536):
            chunk = data[pos:pos+65536]
            if chunk != bytes(len(chunk)):
                out.seek(pos)
                out.write(chunk)
        out.truncate(len(data))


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
        write_image(image, disk)
        hashes.append(sha(image))
    shutil.copyfile(trace, out/'trace.txt')
    save(out/'cuts.json', dict(base_image_sha256=expected, images=hashes,
                               trace_sha256=sha(trace), boot=events[0]))


def version(*args):
    return sp.check_output(args, text=True, timeout=5).splitlines()[0]


def boot(folder, kernel, image, mode, scenario, workload, action, run):
    bid = uuid.uuid4().hex
    cmd = ['qemu-system-riscv64','-machine','virt','-global','virtio-mmio.force-legacy=false',
           '-bios','default','-m','128M','-smp','1','-display','none',
           '-serial',f'file:{folder / "trace.txt"}','-qmp','stdio',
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
    trace.touch(exist_ok=False)
    with (folder/'qmp.txt').open('xb') as log:
        p = sp.Popen(cmd, stdout=log, stderr=sp.STDOUT, stdin=sp.PIPE)
        try:
            deadline = time.monotonic()+30
            with trace.open('rb') as reader:
                pending = b''
                seen_end = False
                while True:
                    lines = (pending+reader.read()).split(b'\n')
                    pending = lines.pop()
                    if any(line.startswith(PREFIX) and b'"TRACE_END"' in line for line in lines):
                        seen_end = True
                    if seen_end and (action != 'recovery-only' or any(
                            marker in trace.read_bytes() for marker in (
                                b'B P4 recovery-only complete before scheduler',
                                b'B P4 boot stopped before scheduler'))):
                        break
                    if p.poll() is not None:
                        raise ValueError('qemu exited before trace end')
                    if time.monotonic() > deadline:
                        raise TimeoutError('boot')
                    time.sleep(.02)
            p.communicate(b'{"execute":"qmp_capabilities"}\n{"execute":"quit"}\n', timeout=4)
        finally:
            if p.poll() is None:
                p.kill()
                p.wait()
            match = re.search(rb'OpenSBI [^\r\n]+',trace.read_bytes())
            manifest.update(qemu_exit=p.returncode, opensbi_version=match[0].decode() if match else 'unknown')
            save(folder/'manifest.json',manifest)
    events, writes = parse(trace,(run,bid),manifest['disk_version'])
    if action == 'recovery-only':
        raw = trace.read_bytes()
        check(b'Init: embedded ELF published' not in raw, 'INIT during recovery')
        if events[-2].get('result') == 0:
            check(b'B P4 recovery-only complete before scheduler' in raw, 'recovery gate')
    messages = [json.loads(line) for line in (folder/'qmp.txt').read_text().splitlines()]
    check(p.returncode == 0 and sum('return' in m for m in messages) == 2 and
          any(m.get('data',{}).get('reason') == 'host-qmp-quit' for m in messages),
          'qemu QMP exit')
    return events, writes


def verify_disk(base, writes, final):
    """INT19 applies to both normal and recovery-only boots, after QEMU exit."""
    image = bytearray(base.read_bytes())
    check(len(image)==SIZE and final.stat().st_size==SIZE, 'image length')
    for block, data in writes:
        image[512*block:512*(block+1)] = data
    check(hashlib.sha256(image).hexdigest()==sha(final), 'untraced disk change')


def validate_journal(body, op_id, last_tx):
    """Check the observable V1 protocol. Disk metadata decoding belongs to fsck."""
    from collections import Counter
    check(body and body[0]['event']=='TX_BEGIN','missing transaction')
    begin = body[0]
    tx = begin['txn_id']
    check(tx > last_tx and begin['op_id']==op_id and 1<=begin['reserve']<=16,
          'transaction owner or reservation')
    for e in body:
        if e['event'] in ('WRITE_OK','TX_COMMITTED','TX_CLEAN'):
            check(e['txn_id']==tx,'transaction id')
    phases = [e['phase'] if e['event']=='WRITE_OK' else e['event'] for e in body]
    n = phases.count('LOG_PAYLOAD')
    check(1<=n<=begin['reserve'],'payload count')
    expected = (['TX_BEGIN'] + ['LOG_PAYLOAD']*n +
                ['LOG_DESC','MODEL_FENCE','LOG_COMMIT','MODEL_FENCE','TX_COMMITTED'] +
                ['HOME_INSTALL']*n + ['MODEL_FENCE','LOG_CLEAR','MODEL_FENCE','TX_CLEAN'])
    check(phases==expected,'journal phase or fence order')
    payload = body[1:n+1]
    desc,commit,clear = body[n+1],body[n+3],body[-3]
    homes = body[n+6:n+6+n]
    check(sorted(e['block'] for e in payload)==list(range(4,4+n)) and
          desc['block']==3 and commit['block']==clear['block']==2,'journal locations')
    check(base64.b64decode(commit['data_b64'])!=bytes(512) and
          base64.b64decode(clear['data_b64'])==bytes(512),'commit or clear bytes')
    check(len({e['block'] for e in homes})==n and all(20<=e['block']<32768 for e in homes),
          'duplicate or invalid home')
    check(Counter(e['data_b64'] for e in homes)==Counter(e['data_b64'] for e in payload),
          'installed bytes differ from payload')
    return tx


def validate_ops(events, workload, mode):
    """The six fixed scenarios each use one small mutation per operation."""
    specs = workload['operations']
    check(specs and mode in ('log','no-log'),'workload')
    stream = list(events)
    if stream and stream[0]['event']=='BOOT':
        check(stream[-1]['event']=='TRACE_END','missing end')
        stream = stream[1:-1]
    # A clean workload base may be mounted through an empty recovery.
    if stream and stream[0]['event']=='RECOVERY_BEGIN':
        check(len(stream)>=2 and stream[0]['commit_state']=='empty' and
              stream[1]['event']=='RECOVERY_END' and stream[1]['result']==0 and
              stream[1]['replayed_blocks']==0,'unclean workload base')
        stream = stream[2:]
    pos = last_tx = 0
    for op in specs:
        check(pos<len(stream) and stream[pos]['event']=='OP_BEGIN','operation start')
        start = stream[pos]
        check(start['op_id']==op['op_id'] and start['op']==op['op'] and
              start['path']==op['path'] and start['length']==len(op['data'].encode()),
              'operation arguments')
        pos += 1
        first = pos
        while pos<len(stream) and stream[pos]['event']!='OP_END':
            pos += 1
        check(pos<len(stream) and stream[pos]['op_id']==op['op_id'],'operation end')
        body = stream[first:pos]
        if mode=='log':
            last_tx = validate_journal(body,op['op_id'],last_tx)
        else:
            if body and body[0]['event']=='TX_BEGIN':
                tx = body[0]['txn_id']
                check(tx>last_tx and body[0]['op_id']==op['op_id'] and
                      body[-1]['event']=='TX_CLEAN' and body[-1]['txn_id']==tx and
                      all(e['txn_id']==tx for e in body if e['event']=='WRITE_OK'),
                      'direct transaction')
                last_tx = tx
                body = body[1:-1]
            writes = [e for e in body if e['event']!='MODEL_FENCE']
            check(writes and all(e['event']=='WRITE_OK' and e['phase']=='DIRECT_HOME'
                                 and 20<=e['block']<32768 for e in writes),'direct writes')
        ret = stream[pos]['return_value']
        check(0<=ret<16 if op['op']=='create' else ret==op['return_value'],'return')
        pos += 1
    check(pos==len(stream),'unexpected workload event')


def metrics(events):
    """One boot per record. Count successful writes, not submitted requests."""
    writes = [e for e in events if e['event']=='WRITE_OK']
    logical = sum(max(0,e['return_value']) for e in events if e['event']=='OP_END'
                  and e['op_id'] in {b['op_id'] for b in events
                                    if b['event']=='OP_BEGIN' and b['op']=='write'})
    return dict(raw_block_writes=len(writes), logical_bytes_written=logical,
                committed_txns=sum(e['event']=='TX_COMMITTED' for e in events),
                aborted_txns=sum(e['event']=='TX_ABORT' for e in events),
                replayed_blocks=sum(e['phase']=='RECOVERY_HOME' for e in writes),
                write_amplification=len(writes)*512/logical if logical else None)
