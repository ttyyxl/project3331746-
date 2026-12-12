"""LitheOS V1 independent read-only filesystem checker."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import stat
import sys
from superblock import check_superblock
from journal import check_journal
from bitmap import check_bitmap
from inode import check_inodes
from ownership import check_ownership
from dirents import check_dirents
from tree import check_tree
from links import check_links

BLOCK_SIZE = 512
TOTAL_BLOCKS = 32768
IMAGE_SIZE = BLOCK_SIZE * TOTAL_BLOCKS


def inspect_image(path):
    report = {
        'schema': 1,
        'stage': 'A4-05C',
        'image': str(path),
        'image_sha256': None,
        'image_bytes': None,
        'structural_ok': None,
        'semantic_ok': None,
        'status': 'INCOMPLETE',
        'errors': [],
        'checks_completed': [],
    }
    with path.open('rb') as stream:
        info = os.fstat(stream.fileno())
        if not stat.S_ISREG(info.st_mode):
            raise ValueError('image must be a regular file')
        report['image_bytes'] = info.st_size
        if info.st_size != IMAGE_SIZE:
            report['errors'].append({
                'code': 'F01',
                'message': 'invalid image size',
                'expected': IMAGE_SIZE,
                'actual': info.st_size,
            })
            report['status'] = 'INVALID'
            report['structural_ok'] = False
            return report
        data = stream.read(IMAGE_SIZE + 1)
        if len(data) != IMAGE_SIZE:
            raise OSError('image size changed during read')

    report['image_sha256'] = hashlib.sha256(data).hexdigest()
    report['checks_completed'].append('image_size')
    if any(data[:BLOCK_SIZE]):
        report['errors'].append({
            'code': 'F01',
            'block': 0,
            'message': 'reserved block must be zero',
        })
        report['status'] = 'INVALID'
        report['structural_ok'] = False
    report['checks_completed'].append('reserved_block_zero')
    check_superblock(data, report)
    if not report['errors']:
        check_journal(data, report)
    if (not report['errors'] and
            report.get('journal', {}).get('state') == 'EMPTY'):
        bitmap = check_bitmap(data, report)
        active, owners = check_inodes(data, bitmap, report)
        check_ownership(bitmap, owners, report)
        if not report['errors']:
            edges, parents = check_dirents(data, active, report)
            if not report['errors']:
                incoming = check_tree(active, edges, report)
                if not report['errors']:
                    check_links(active, incoming, report)
    return report


def main():
    parser = argparse.ArgumentParser(
        description='LitheOS independent read-only fsck')
    parser.add_argument('--image', required=True, type=Path)
    parser.add_argument('--expect', type=Path)
    parser.add_argument('--json', required=True, type=Path)
    args = parser.parse_args()
    try:
        inputs = [args.image]
        if args.expect is not None:
            inputs.append(args.expect)
        if any(args.json.resolve() == p.resolve() for p in inputs):
            raise ValueError('report would overwrite input')
        if args.json.exists() or args.json.is_symlink():
            raise ValueError('report already exists')
        if args.expect is not None:
            expected = json.loads(args.expect.read_text(encoding='utf-8'))
            if not isinstance(expected, dict):
                raise ValueError('expectation must be a JSON object')
        report = inspect_image(args.image)
        report['expect_supplied'] = args.expect is not None
        report['pending'] = [
            'semantic expectation checks',
        ]
        with args.json.open('x', encoding='utf-8') as out:
            json.dump(report, out, indent=2, ensure_ascii=False)
            out.write('\n')
        print('Status:', report['status'])
        print('Report:', args.json)
        if report['status'] == 'RECOVERY_REQUIRED':
            return 4
        return 1 if report['status'] == 'INVALID' else 3
    except (OSError, ValueError) as error:
        print('fsck:', error, file=sys.stderr)
        return 2


if __name__ == '__main__':
    sys.exit(main())
