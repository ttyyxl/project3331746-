"""Independent LitheOS V1 superblock decoder and validator."""
import struct
import zlib

FIELDS = (
    'magic', 'format_version', 'block_bytes', 'total_blocks',
    'inode_count', 'inode_start', 'inode_blocks',
    'bitmap_start', 'bitmap_blocks', 'data_start',
    'log_commit', 'log_desc', 'log_payload', 'log_capacity',
    'root_ino', 'features',
)

EXPECTED = (
    0x4c495448, 1, 512, 32768,
    256, 20, 32, 52, 8, 60,
    2, 3, 4, 16, 1, 0,
)


def check_superblock(data, report):
    raw = data[512:1024]
    if len(raw) != 512:
        raise ValueError('superblock is incomplete')

    values = struct.unpack_from('<16I', raw, 0)
    stored_crc = struct.unpack_from('<I', raw, 508)[0]
    canonical = bytearray(raw)
    canonical[508:512] = bytes(4)
    computed_crc = zlib.crc32(canonical) & 0xffffffff

    report['superblock'] = dict(zip(FIELDS, values))
    report['superblock']['stored_crc32'] = f'{stored_crc:08x}'
    report['superblock']['computed_crc32'] = f'{computed_crc:08x}'

    def error(field, expected, actual):
        report['errors'].append({
            'code': 'F01',
            'block': 1,
            'field': field,
            'expected': expected,
            'actual': actual,
            'message': 'invalid superblock ' + field,
        })

    for field, expected, actual in zip(FIELDS, EXPECTED, values):
        if expected != actual:
            error(field, expected, actual)

    if any(raw[64:508]):
        error('reserved', 'all zero', 'nonzero bytes')

    if stored_crc != computed_crc:
        error('crc32', f'{computed_crc:08x}', f'{stored_crc:08x}')

    report['checks_completed'].extend([
        'superblock_v1_fixed_layout',
        'superblock_reserved_zero',
        'superblock_crc32',
    ])
    if report['errors']:
        report['structural_ok'] = False
        report['status'] = 'INVALID'
