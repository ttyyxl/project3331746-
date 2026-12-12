"""V1 block ownership. Call after check_inodes, before directory checks."""
if __package__:
    from .bitmap import allocated_data_blocks
else:
    from bitmap import allocated_data_blocks


def check_ownership(bitmap, owners, report):
    allocated = allocated_data_blocks(bitmap)
    claimed = set(owners)
    errors = report['errors']
    incomplete = any(e['code'] in ('F04', 'F05', 'F07') for e in errors)
    duplicates = sorted(b for b, refs in owners.items() if len(refs) > 1)
    for b in duplicates:
        errors.append(dict(code='F06', block=b, references=owners[b],
                           message='block referenced by multiple slots'))
    missing = sorted(claimed - allocated)
    leaks = None if incomplete else sorted(allocated - claimed)
    for b in leaks or []:
        errors.append(dict(code='F11', block=b, message='allocated block has no owner'))
    # A missing allocation was already reported by the inode walker as F05.
    report['ownership'] = dict(duplicate_blocks=duplicates, leaked_blocks=leaks,
                               referenced_but_free=missing, leak_scan_complete=not incomplete)
    report['checks_completed'].append('duplicate_references')
    if not incomplete:
        report['checks_completed'].append('bitmap_ownership')
    if errors:
        report.update(status='INVALID', structural_ok=False)
