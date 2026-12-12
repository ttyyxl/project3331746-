"""Independent LitheOS V1 inode and block-pointer inspection."""
import struct

if __package__:
    from .bitmap import is_allocated
else:
    from bitmap import is_allocated

BLOCK_SIZE = 512
INODE_START = 20
INODE_COUNT = 256
INODE_SIZE = 64
DATA_START = 60
TOTAL_BLOCKS = 32768
MAX_FILE_SIZE = 69632
MAX_DIR_SIZE = 2048
DINODE = struct.Struct('<HHI8III4I')


def read_inode(data, ino):
    if len(data) != TOTAL_BLOCKS * BLOCK_SIZE:
        raise ValueError('invalid image size')
    if type(ino) is not int or not 0 <= ino < INODE_COUNT:
        raise ValueError('invalid inode number')
    offset = INODE_START * BLOCK_SIZE + ino * INODE_SIZE
    fields = DINODE.unpack_from(data, offset)
    return {
        'ino': ino,
        'type': fields[0],
        'nlink': fields[1],
        'size': fields[2],
        'direct': list(fields[3:11]),
        'indirect': fields[11],
        'generation': fields[12],
        'reserved': list(fields[13:17]),
    }


def check_inodes(data, bitmap, report):
    if len(data) != BLOCK_SIZE * TOTAL_BLOCKS:
        raise ValueError('invalid image size')
    if len(bitmap) != 4096:
        raise ValueError('invalid bitmap length')
    active = {}
    owners = {}
    initial_errors = len(report['errors'])

    def error(code, ino, field, message, block=None):
        record = {'code': code, 'inode': ino,
                  'field': field, 'message': message}
        if block is not None:
            record['block'] = block
        report['errors'].append(record)

    def claim(ino, block, field):
        if not DATA_START <= block < TOTAL_BLOCKS:
            error('F05', ino, field, 'block outside data region', block)
            return False
        owners.setdefault(block, []).append({'inode': ino, 'field': field})
        if not is_allocated(bitmap, block):
            error('F05', ino, field, 'referenced block marked free', block)
            return False
        return True

    for ino in range(INODE_COUNT):
        node = read_inode(data, ino)
        kind = node['type']
        size = node['size']
        if ino == 0:
            offset = INODE_START * BLOCK_SIZE
            if any(data[offset:offset + INODE_SIZE]):
                error('F04', ino, 'reserved_inode', 'inode zero must be empty')
            continue
        if kind == 0:
            if (node['nlink'] or size or any(node['direct']) or
                    node['indirect'] or any(node['reserved'])):
                error('F04', ino, 'free_inode', 'free inode retains live fields')
            continue
        if kind not in (1, 2):
            error('F04', ino, 'type', 'unknown inode type')
            continue
        active[ino] = node
        node['data_blocks'] = []
        if any(node['reserved']):
            error('F04', ino, 'reserved', 'nonzero inode reserved fields')
        if kind == 1 and size > MAX_FILE_SIZE:
            error('F04', ino, 'size', 'regular file exceeds maximum size')
            continue
        if kind == 2 and (size > MAX_DIR_SIZE or size % 32 != 0):
            error('F04', ino, 'size', 'invalid directory size')
            continue
        needed = (size + BLOCK_SIZE - 1) // BLOCK_SIZE
        for index, block in enumerate(node['direct']):
            field = 'direct[' + str(index) + ']'
            if index < min(needed, 8):
                if block == 0:
                    error('F07', ino, field, 'missing required direct block')
                elif claim(ino, block, field):
                    node['data_blocks'].append(block)
            elif block != 0:
                error('F07', ino, field, 'unused direct pointer must be zero', block)

        indirect = node['indirect']
        if needed <= 8:
            if indirect != 0:
                error('F07', ino, 'indirect', 'unexpected indirect pointer', indirect)
            continue
        if indirect == 0:
            error('F07', ino, 'indirect', 'missing indirect index')
            continue
        if not claim(ino, indirect, 'indirect'):
            continue
        entries = struct.unpack_from('<128I', data, indirect * BLOCK_SIZE)
        for index, block in enumerate(entries):
            field = 'indirect[' + str(index) + ']'
            if index < needed - 8:
                if block == 0:
                    error('F07', ino, field, 'missing indirect data block')
                elif claim(ino, block, field):
                    node['data_blocks'].append(block)
            elif block != 0:
                error('F07', ino, field, 'unused indirect entry must be zero', block)

    report['inode_summary'] = {
        'allocated_inodes': len(active),
        'regular_files': sum(n['type'] == 1 for n in active.values()),
        'directories': sum(n['type'] == 2 for n in active.values()),
        'distinct_referenced_blocks': len(owners),
    }
    report['checks_completed'].append('inode_fields_and_block_pointers')
    if len(report['errors']) > initial_errors:
        report['structural_ok'] = False
        report['status'] = 'INVALID'
    return active, owners
