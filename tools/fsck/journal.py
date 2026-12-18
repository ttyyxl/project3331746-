"""Read-only LitheOS V1 journal validation (F02)."""
import struct
import zlib

BLOCK_SIZE = 512
COMMIT_MAGIC = 0x4c434f4d
DESC_MAGIC = 0x4c444553
CAPACITY = 16


def crc_zeroed(raw, offset):
    buf = bytearray(raw)
    buf[offset:offset + 4] = bytes(4)
    return zlib.crc32(buf) & 0xffffffff


def check_journal(data, report):
    def block(number):
        start = number * BLOCK_SIZE
        return data[start:start + BLOCK_SIZE]

    journal = {'state': 'UNKNOWN'}
    report['journal'] = journal
    report['checks_completed'].append('journal_validation')

    def fail(number, field, message):
        journal['state'] = 'CORRUPT'
        report['status'] = 'INVALID'
        report['structural_ok'] = False
        report['errors'].append({
            'code': 'F02', 'block': number,
            'field': field, 'message': message,
        })

    commit = block(2)
    if not any(commit):
        journal['state'] = 'EMPTY'
        return

    magic, version, txn, count, desc_crc, commit_crc, flags = (
        struct.unpack_from('<IIQIIII', commit, 0))
    journal.update({'txn_id': txn, 'count': count})

    if magic != COMMIT_MAGIC:
        return fail(2, 'magic', 'invalid commit magic')
    if version != 1:
        return fail(2, 'version', 'invalid commit version')
    if not 1 <= count <= CAPACITY:
        return fail(2, 'count', 'commit count out of range')
    if flags != 0 or any(commit[32:]):
        return fail(2, 'reserved', 'nonzero commit flags or padding')
    if crc_zeroed(commit, 24) != commit_crc:
        return fail(2, 'commit_crc', 'commit CRC mismatch')

    desc = block(3)
    dmagic, dversion, dtxn, dcount, stored_crc, reserved = (
        struct.unpack_from('<IIQIIQ', desc, 0))
    if dmagic != DESC_MAGIC:
        return fail(3, 'magic', 'invalid descriptor magic')
    if dversion != 1:
        return fail(3, 'version', 'invalid descriptor version')
    if dtxn != txn:
        return fail(3, 'txn_id', 'transaction ID mismatch')
    if dcount != count:
        return fail(3, 'count', 'descriptor count mismatch')
    if reserved != 0 or any(desc[32 + count * 8:]):
        return fail(3, 'reserved', 'nonzero unused descriptor bytes')
    if crc_zeroed(desc, 20) != stored_crc:
        return fail(3, 'descriptor_crc', 'descriptor CRC mismatch')
    if desc_crc != stored_crc:
        return fail(2, 'descriptor_crc', 'commit references wrong descriptor')

    targets = []
    for i in range(count):
        target, payload_crc = struct.unpack_from('<II', desc, 32 + 8 * i)
        if not 20 <= target < 32768:
            return fail(3, 'target', 'target out of range: ' + str(target))
        if target in targets:
            return fail(3, 'target', 'duplicate target: ' + str(target))
        targets.append(target)
        actual = zlib.crc32(block(4 + i)) & 0xffffffff
        if actual != payload_crc:
            return fail(4 + i, 'payload_crc', 'payload CRC mismatch')

    journal['targets'] = targets
    journal['state'] = 'RECOVERY_REQUIRED'
    report['status'] = 'RECOVERY_REQUIRED'
