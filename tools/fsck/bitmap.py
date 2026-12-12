"""Independent LitheOS V1 allocation bitmap checks."""

BLOCK_SIZE = 512
TOTAL_BLOCKS = 32768
BITMAP_START = 52
BITMAP_BLOCKS = 8
DATA_START = 60
BITMAP_BYTES = BITMAP_BLOCKS * BLOCK_SIZE


def read_bitmap(data):
    if len(data) != TOTAL_BLOCKS * BLOCK_SIZE:
        raise ValueError('invalid image size for bitmap')
    start = BITMAP_START * BLOCK_SIZE
    end = start + BITMAP_BYTES
    return bytes(data[start:end])


def is_allocated(bitmap, block):
    if len(bitmap) != BITMAP_BYTES:
        raise ValueError('invalid bitmap length')
    if type(block) is not int or not 0 <= block < TOTAL_BLOCKS:
        raise ValueError('block number out of range')
    return bool(bitmap[block // 8] & (1 << (block % 8)))


def allocated_data_blocks(bitmap):
    if len(bitmap) != BITMAP_BYTES:
        raise ValueError('invalid bitmap length')
    return {block for block in range(DATA_START, TOTAL_BLOCKS)
            if is_allocated(bitmap, block)}


def check_bitmap(data, report):
    bitmap = read_bitmap(data)
    missing = [block for block in range(DATA_START)
               if not is_allocated(bitmap, block)]
    allocated = sum(byte.bit_count() for byte in bitmap)
    reserved = DATA_START - len(missing)
    report['bitmap'] = {
        'start_block': BITMAP_START,
        'bitmap_blocks': BITMAP_BLOCKS,
        'total_blocks': TOTAL_BLOCKS,
        'allocated_blocks': allocated,
        'free_blocks': TOTAL_BLOCKS - allocated,
        'reserved_blocks': DATA_START,
        'allocated_reserved_blocks': reserved,
        'allocated_data_blocks': allocated - reserved,
        'missing_reserved_blocks': missing,
    }
    for block in missing:
        report['errors'].append({
            'code': 'F03',
            'block': block,
            'bitmap_block': BITMAP_START + block // (BLOCK_SIZE * 8),
            'field': 'reserved_allocation',
            'message': 'fixed reserved block is marked free',
        })
    report['checks_completed'].append('fixed_reserved_bitmap')
    if missing:
        report['structural_ok'] = False
        report['status'] = 'INVALID'
    return bitmap
