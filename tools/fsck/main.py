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
from expect import parse_expect, evaluate

BLOCK_SIZE = 512
TOTAL_BLOCKS = 32768
IMAGE_SIZE = BLOCK_SIZE * TOTAL_BLOCKS


def inspect_image(path, states=None):
    report = {
        'schema': 1,
        'stage': 'A4-06D',
        'disk_version': None,
        'structural_checked': True,
        'semantic_checked': False,
        'expect_supplied': states is not None,
        'matched_state': None,
        'needs_recovery': False,
        'counts': {'allocated_inodes': None, 'owned_data_blocks': None},
        'warnings': [],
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
    sb = report['superblock']
    report['disk_version'] = sb['format_version']
    # Do not misclassify a damaged magic or CRC as a version mismatch.
    if (sb['magic'] == 0x4c495448 and sb['stored_crc32'] == sb['computed_crc32']
            and sb['format_version'] != 1):
        report.update(status='UNSUPPORTED_VERSION', structural_checked=False, structural_ok=None)
        return report
    if not report['errors']:
        check_journal(data, report)
        if report['journal']['state'] == 'RECOVERY_REQUIRED':
            report.update(needs_recovery=True, structural_checked=False)
            return report
        if report['journal']['state'] == 'CORRUPT':
            report['status'] = 'CORRUPT_JOURNAL'
            return report
    if (not report['errors'] and
            report.get('journal', {}).get('state') == 'EMPTY'):
        bitmap = check_bitmap(data, report)
        active, owners = check_inodes(data, bitmap, report)
        check_ownership(bitmap, owners, report)
        report['counts'] = dict(allocated_inodes=len(active), owned_data_blocks=len(owners))
        if not report['errors']:
            edges, parents = check_dirents(data, active, report)
            if not report['errors']:
                incoming = check_tree(active, edges, report)
                if not report['errors']:
                    check_links(active, incoming, report)
        if not report['errors']:
            report.update(structural_ok=True, status='STRUCTURAL_OK')
            if states is not None:
                report.update(evaluate(data, active, edges, parents, states))
                report['checks_completed'].append('semantic_expectations')
                report['status'] = 'PASS' if report['semantic_ok'] else 'SEMANTIC_MISMATCH'
    return report


def main():
    parser = argparse.ArgumentParser(allow_abbrev=False,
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
        if not all(p.is_file() for p in inputs):
            raise ValueError('inputs must be regular files')
        states = None
        if args.expect is not None:
            states = parse_expect(args.expect.read_text(encoding='utf-8'))
        report = inspect_image(args.image, states)
        report['exit_code'] = {
            'STRUCTURAL_OK': 0, 'PASS': 0, 'INVALID': 1, 'SEMANTIC_MISMATCH': 1,
            'UNSUPPORTED_VERSION': 2, 'RECOVERY_REQUIRED': 3, 'CORRUPT_JOURNAL': 4,
        }[report['status']]
        with args.json.open('x', encoding='utf-8') as out:
            json.dump(report, out, indent=2, ensure_ascii=False)
            out.write('\n')
        print('Status:', report['status'])
        print('Report:', args.json)
        return report['exit_code']
    except (OSError, ValueError, RecursionError, RuntimeError) as error:
        print('fsck:', error, file=sys.stderr)
        return 2


if __name__ == '__main__':
    sys.exit(main())
