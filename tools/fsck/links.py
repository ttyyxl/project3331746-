"""F10: LitheOS V1 single-name ownership and nlink checks."""


def check_links(active, incoming, report):
    if incoming is None or report['errors']:
        return
    if set(active) != set(incoming):
        raise ValueError('incomplete incoming reference counts')

    errors = report['errors']
    for ino, node in sorted(active.items()):
        nlink = node['nlink']
        count = incoming[ino]
        expected = 0 if ino == 1 else 1
        if type(count) is not int or count < 0:
            raise ValueError('invalid incoming reference count')
        if nlink != 1:
            errors.append({
                'code': 'F10', 'inode': ino,
                'field': 'nlink', 'expected': 1, 'actual': nlink,
                'message': 'V1 active inode must have nlink equal to one',
            })
        if count != expected:
            errors.append({
                'code': 'F10', 'inode': ino,
                'field': 'ordinary_references',
                'expected': expected, 'actual': count,
                'message': 'invalid ordinary directory reference count',
            })

    report['link_summary'] = {
        'active_inodes': len(active),
        'ordinary_references': sum(incoming.values()),
        'root_references': incoming.get(1, 0),
    }
    report['checks_completed'].append('single_name_ownership')
    if errors:
        report['status'] = 'INVALID'
        report['structural_ok'] = False
