"""以独立镜像启动 RV64，核对事务事件、拒绝路径及整盘字节。"""
import base64
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import struct
import uuid
import zlib

if not __debug__:
    raise RuntimeError('验证时必须启用 Python 断言')
run_id = uuid.uuid4().hex
keys = set()
logs = Path(sys.argv[1])
logs.mkdir(parents=True, exist_ok=False)
build = Path('build/bc-fs-probe')
base = Path('base.img').read_bytes()
assert len(base) == 16 * 1024 * 1024 and not any(base[1024:1536])


def run(name, before, marker):
    disk = build / (logs.name + '-' + name + '.img')
    disk.write_bytes(before)
    cmd = ['qemu-system-riscv64']
    if 'QEMU_DATA' in os.environ:
        cmd += ['-L', os.environ['QEMU_DATA']]
    cmd += ['-fw_cfg', f'name=opt/litheos/run_id,string={run_id}',
            '-fw_cfg', f'name=opt/litheos/boot_id,string={name}', '-machine', 'virt', '-bios', 'default', '-m', '128M', '-smp', '1',
            '-nographic', '-kernel', str(build / 'kernel.elf'),
            '-global', 'virtio-mmio.force-legacy=false', '-drive',
            f'file={disk},if=none,format=raw,cache=writethrough,id=hd0',
            '-device', 'virtio-blk-device,drive=hd0']
    (logs / (name + '.cmd')).write_text(' '.join(cmd))
    log = logs / (name + '.log')
    with log.open('wb') as f:
        rc = subprocess.run(cmd, stdout=f, stderr=subprocess.STDOUT, timeout=30).returncode
    (logs / (name + '.status')).write_text(str(rc))
    raw = log.read_text()
    assert rc == 0 and marker in raw and 'panic' not in raw.lower(), name
    assert 'CWD: ownership PASS' in raw
    events = [json.loads(line[9:]) for line in raw.splitlines() if line.startswith('@@LITHE1 ')]
    assert events[0]['event'] == 'BOOT' and events[-1]['event'] == 'TRACE_END'
    replay = bytearray(before)
    writes = 0
    for seq, e in enumerate(events, 1):
        assert (e['run_id'], e['boot_id']) == (run_id, name)
        if e['event'] == 'TX_BEGIN':
            key = (run_id, name, e['txn_id'])
            assert key not in keys and e['txn_id'] > 0
            keys.add(key)
        assert e['seq'] == seq and e['event'] != 'WRITE_ERROR'
        if e['event'] == 'WRITE_OK':
            writes += 1
            data = base64.b64decode(e['data_b64'], validate=True)
            assert e['write_index'] == writes and len(data) == 512
            assert zlib.crc32(data) == int(e['data_crc32'], 16)
            pos = e['block'] * 512
            replay[pos:pos + 512] = data
    after = disk.read_bytes()
    assert events[-1]['success_write_count'] == writes and replay == after
    print(name, 'exit', rc, 'writes', writes, 'SHA256',
          hashlib.sha256(before).hexdigest(), hashlib.sha256(after).hexdigest())
    return after, events


if sys.argv[2:] == ['--file']:
    saved, events = run('file-write', base, 'FILE: create and split write PASS')
    assert [(e['op_id'], e['txn_id']) for e in events if e['event'] == 'TX_BEGIN'] == [
        (101, 1), (102, 2), (102, 3)]
    assert [(e['op_id'], e['return_value']) for e in events if e['event'] == 'OP_END'] == [
        (101, 0), (102, 2500)]
    assert [e['txn_id'] for e in events if e['event'] == 'TX_CLEAN'] == [1, 2, 3]
    assert all(e['phase'] != 'NONE' and e['txn_id'] in (1, 2, 3)
               for e in events if e['event'] == 'WRITE_OK')
    reopened, events = run('file-read', saved, 'FILE: reboot read and close without writes PASS')
    assert reopened == saved and events[-1]['success_write_count'] == 0
    subprocess.run([sys.executable, '-B', 'tools/fsck/main.py', '--image',
                    str(build / (logs.name + '-file-read.img')),
                    '--json', str(logs / 'file-fsck.json')], check=True)
    # 故障镜像只用于耗尽分配器，不能用于结构验收。
    full = bytearray(saved)
    # 将唯一测试文件的末块补齐到块边界，下一字节必须新分配。
    ino, name = struct.unpack_from('<I28s', full, 60*512 + 64)
    assert name.rstrip(b'\0') == b'journal-test'
    size_at = 20*512 + ino*64 + 4
    assert struct.unpack_from('<I', full, size_at)[0] == 2500
    struct.pack_into('<I', full, size_at, 2560)
    full[52*512:60*512] = b'\xff' * (8*512)
    rejected, events = run('file-full', full, 'FILE: full bitmap rollback PASS')
    assert rejected == full and events[-1]['success_write_count'] == 0
    assert [e['errno'] for e in events if e['event'] == 'TX_ABORT'] == [28, 28]
    print('文件操作、分段事务关联、重启读回和只读零写入通过')
    sys.exit(0)


pending, events = run('prepare', base, '已提交未安装 PASS')
assert [e['txn_id'] for e in events if e['event'] == 'TX_BEGIN'] == [1, 2, 3, 4]
assert [(e['txn_id'], e['errno']) for e in events if e['event'] == 'TX_ABORT'] == [(1, 201)]
assert 'CACHE: held slots, ENOMEM and reuse PASS' in (logs / 'prepare.log').read_text()
assert 'CACHE: 64 slots, 16 pins, 128 misses, abort PASS' in (logs / 'prepare.log').read_text()
for tx in (2, 3):
    start = next(i for i, e in enumerate(events) if e['event'] == 'TX_BEGIN' and e['txn_id'] == tx)
    part = events[start:start + 12]
    assert [e.get('phase', e['event']) for e in part] == [
        'TX_BEGIN', 'LOG_PAYLOAD', 'LOG_DESC', 'MODEL_FENCE', 'LOG_COMMIT',
        'MODEL_FENCE', 'TX_COMMITTED', 'HOME_INSTALL', 'MODEL_FENCE',
        'LOG_CLEAR', 'MODEL_FENCE', 'TX_CLEAN']
    assert all(e.get('txn_id', tx) == tx for e in part)
assert pending[-1024:] == base[-1024:]
for name, pos in [('bad-commit', 1024), ('bad-last', 5 * 512 + 511)]:
    broken = bytearray(pending)
    broken[pos] ^= 1
    after, events = run(name, broken, '拒绝坏日志 PASS')
    assert after == broken and events[-1]['success_write_count'] == 0
    assert events[-2]['replayed_blocks'] == 0 and events[-2]['result'] == -200
after, events = run('recover', pending, '恢复及旧缓存失效 PASS')
end, = [e for e in events if e['event'] == 'RECOVERY_END']
assert end['replayed_blocks'] == 2 and end['result'] == 0
assert [e['txn_id'] for e in events if e['event'] == 'TX_BEGIN'] == [5]
assert all(e['txn_id'] == 4 for e in events if e['event'] == 'WRITE_OK')
assert [e['phase'] for e in events if e['event'] == 'WRITE_OK'] == [
    'RECOVERY_HOME', 'RECOVERY_HOME', 'RECOVERY_CLEAR']
expected = bytearray(pending)
expected[1024:1536] = bytes(512)
expected[-1024:] = pending[2048:3072]
assert after == expected
subprocess.run([sys.executable, '-B', 'tools/fsck/main.py', '--image', str(build / (logs.name + '-recover.img')),
                '--json', str(logs / 'fsck.json')], check=True)
# 由实际恢复轨迹生成每一个成功写前缀，在独立副本中再次启动。
prefix = bytearray(pending)
for e in events:
    if e['event'] != 'WRITE_OK':
        continue
    offset = e['block'] * 512
    prefix[offset:offset + 512] = base64.b64decode(e['data_b64'], validate=True)
    index = e['write_index']
    name = f'recovery-cut-{index}'
    marker = '干净重启编号 PASS' if index == 3 else '恢复及旧缓存失效 PASS'
    recovered, trace = run(name, prefix, marker)
    assert recovered == expected
    end, = [item for item in trace if item['event'] == 'RECOVERY_END']
    assert end['result'] == 0 and end['replayed_blocks'] == (0 if index == 3 else 2)
    assert [item['txn_id'] for item in trace if item['event'] == 'TX_BEGIN'] == (
        [1] if index == 3 else [5])
    assert trace[-1]['success_write_count'] == (0 if index == 3 else 3)
    subprocess.run([sys.executable, '-B', 'tools/fsck/main.py', '--image',
                    str(build / (logs.name + '-' + name + '.img')),
                    '--json', str(logs / (name + '.json'))], check=True)

clean, events = run('clean-restart', after, '干净重启编号 PASS')
assert clean == after and [e['txn_id'] for e in events if e['event'] == 'TX_BEGIN'] == [1]
assert (run_id, 'prepare', 1) in keys and (run_id, 'clean-restart', 1) in keys

# 仅修改待恢复副本中 V1 已有编号及关联 CRC，构造合法最大编号。
limit = bytearray(pending)
for off in (1536, 1024):
    struct.pack_into('<Q', limit, off + 8, 2**64 - 1)
    crc_at = off + (20 if off == 1536 else 24)
    struct.pack_into('<I', limit, crc_at, 0)
    crc = zlib.crc32(limit[off:off + 512])
    struct.pack_into('<I', limit, crc_at, crc)
    if off == 1536:
        struct.pack_into('<I', limit, 1024 + 20, crc)
result, events = run('max-id', limit, '恢复最大编号拒绝回绕 PASS')
assert not any(e['event'] == 'TX_BEGIN' for e in events)
assert [e['txn_id'] for e in events if e['event'] == 'WRITE_OK'] == [2**64 - 1] * 3
limit[1024:1536] = bytes(512)
limit[-1024:] = limit[2048:3072]
assert result == limit
print('联合事务标识', sorted(keys))
print('J4/J5、事件顺序、全盘比对通过')
