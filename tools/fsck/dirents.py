"""F08: decode V1 directory slots after inode and ownership validation."""
import struct


def check_dirents(data, active, report):
    """Return byte-name edges and dotdot targets for the later tree walk."""
    if report['errors']:
        return {}, {}
    edges, parents = {}, {}
    errors = report['errors']
    for ino, node in sorted(active.items()):
        if node['type'] != 2:
            continue
        size, blocks = node['size'], node['data_blocks']
        if not 0 <= size <= 2048 or size % 32 or len(blocks) != (size+511)//512:
            raise ValueError('incomplete directory mapping')
        if any(not 60 <= b < 32768 or (b+1)*512 > len(data) for b in blocks):
            raise ValueError('unsafe directory block')
        edges[ino] = []
        seen = set()

        def fail(field, message, slot=None):
            item = dict(code='F08', inode=ino, field=field, message=message)
            if slot is not None:
                item.update(slot=slot, block=blocks[slot//16])
            errors.append(item)

        for slot in range(size//32):
            offset = blocks[slot//16]*512 + (slot%16)*32
            target, raw = struct.unpack_from('<I28s', data, offset)
            if not target:
                if any(raw):
                    fail('empty_slot', 'unused slot is not zero', slot)
                continue
            name, sep, tail = raw.partition(bytes(1))
            if not sep or not name or b'/' in name:
                fail('name', 'empty, unterminated or slash-containing name', slot)
                continue
            if name in seen:
                fail('duplicate_name', 'duplicate name bytes: '+name.hex(), slot)
                continue
            seen.add(name)
            if not 1 <= target < 256 or target not in active:
                fail('target', 'invalid or inactive inode '+str(target), slot)
                continue
            if name == b'.':
                if target != ino:
                    fail('dot', 'dot must refer to self', slot)
            elif name == b'..':
                if active[target]['type'] != 2 or (ino == 1 and target != 1) or (ino != 1 and target == ino):
                    fail('dotdot', 'invalid parent directory', slot)
                else:
                    parents[ino] = target
            else:
                edges[ino].append((name, target, slot))
        for name, field in ((b'.','dot'), (b'..','dotdot')):
            if name not in seen:
                fail(field, 'missing required dot entry')
    for parent, entries in edges.items():
        for _, child, slot in entries:
            if child in parents and parents[child] != parent:
                errors.append(dict(code='F08', inode=child, field='dotdot',
                                   parent_inode=parent, parent_slot=slot,
                                   message='parent entry disagrees with dotdot'))
    report['checks_completed'].append('directory_slots')
    report['directory_summary'] = dict(directories=len(edges), ordinary_entries=sum(map(len,edges.values())))
    if errors:
        report.update(status='INVALID', structural_ok=False)
    return edges, parents
