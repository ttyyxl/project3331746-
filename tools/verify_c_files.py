"""在独立新目录制作 V1 镜像，启动两次，逐轮保存串口、状态与结构报告。"""
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
import sys

if len(sys.argv) != 2:
    raise SystemExit('用法 python3 tools/verify_c_files.py 仓库外新目录')
out = Path(sys.argv[1]).resolve()
out.mkdir(parents=True, exist_ok=False)
build = Path('build/bc-fs-probe')
elf = (build / 'init.elf').read_bytes()
if not elf.startswith(b'\x7fELF') or not 4096 < len(elf) <= 69632:
    raise SystemExit('需要长度在 4097 至 69632 字节之间的 ELF')
subprocess.run([sys.executable, str(Path('tools/mkfs/mkfs.py').resolve())],
               cwd=out, check=True)
disk = out / 'base.img'
cmd = ['qemu-system-riscv64']
if os.getenv('QEMU_DATA'):
    cmd += ['-L', os.environ['QEMU_DATA']]
cmd += ['-machine', 'virt', '-bios', 'default', '-m', '128M', '-smp', '1',
        '-nographic', '-kernel', str(build / 'kernel.elf'),
        '-global', 'virtio-mmio.force-legacy=false', '-drive',
        f'file={disk},if=none,format=raw,cache=writethrough,id=hd0',
        '-device', 'virtio-blk-device,drive=hd0']
summary = dict(command=cmd, elf_size=len(elf), elf_sha256=hashlib.sha256(elf).hexdigest(),
               boots=[])

def check_disk(raw):
    """不调用内核映射逻辑，直接按 V1 解释目录和索引。"""
    def inode(number):
        return struct.unpack_from('<HHI8II', raw, 20 * 512 + number * 64)

    def lookup(parent, name):
        node = inode(parent)
        if node[0] != 2:
            raise ValueError('父节点不是目录')
        for slot in range(node[2] // 32):
            pos = node[3 + slot // 16] * 512 + slot % 16 * 32
            ino, label = struct.unpack_from('<I28s', raw, pos)
            if ino and label.rstrip(b'\0') == name:
                return ino
        raise ValueError(name)

    directory = lookup(1, b'bin')
    for name, expected in [(b'app', elf),
                           (b'limit', bytes((i * 17 + i // 512) % 256 for i in range(69632)))]:
        node = inode(lookup(directory, name))
        if node[0] != 1 or node[2] != len(expected) or not node[11]:
            raise ValueError('文件类型、长度或间接索引异常')
        blocks = node[3:11] + struct.unpack_from('<128I', raw, node[11] * 512)
        payload = b''.join(raw[b*512:(b+1)*512] for b in blocks[:(node[2]+511)//512])
        if payload[:node[2]] != expected or any(payload[node[2]:]):
            raise ValueError('磁盘文件内容或尾部填充不匹配')
        print(name.decode(), len(expected), hashlib.sha256(payload[:node[2]]).hexdigest())


for boot, expected in enumerate([
        ['ELF and 69632 bytes persisted'],
        ['reboot ELF byte compare and shared offset', 'chunked ELF and stats',
         'directory pagination truncate and reclaim']], 1):
    log = out / f'boot{boot}.log'
    with log.open('wb') as stream:
        res = subprocess.run(cmd, stdout=stream, stderr=subprocess.STDOUT, timeout=40)
    (out / f'boot{boot}.status').write_text(str(res.returncode))
    text = log.read_text()
    if boot == 2 and "C8: reclaim validation PASS" not in text:
        raise SystemExit(f"回收校验未通过，检查 {log}")
    if boot == 2 and "C7: metadata rollback PASS" not in text:
        raise SystemExit(f"元数据回滚未通过，检查 {log}")
    expected.append('pipe EOF EPIPE partial allocation rollback')
    if res.returncode or 'panic' in text.lower() or any(
            f'C5: {mark} PASS' not in text for mark in expected):
        raise SystemExit(f'第 {boot} 次启动失败，检查 {log}')
    report = out / f'fsck{boot}.json'
    subprocess.run([sys.executable, '-B', 'tools/fsck/main.py', '--image', str(disk),
                    '--json', str(report)], check=True)
    result = json.loads(report.read_text())
    if result['errors'] or not result['ownership']['leak_scan_complete']:
        raise SystemExit('结构检查未通过')
    summary['boots'].append(dict(exit=res.returncode, checks=expected,
                                 sha256=hashlib.sha256(disk.read_bytes()).hexdigest()))
    if boot == 1:
        check_disk(disk.read_bytes())
        (out / 'persisted.img').write_bytes(disk.read_bytes())
(out / 'summary.json').write_text(json.dumps(summary, ensure_ascii=False, indent=2))
print('两次启动及结构检查通过，ELF 字节数', len(elf))
