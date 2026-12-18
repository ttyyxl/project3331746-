"""F10 standalone and F09-to-F10 interface regression."""
from pathlib import Path
from datetime import datetime, timezone
import subprocess
import hashlib
import json

from fsck.links import check_links
from fsck.tree import check_tree

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build' / ('fsck-links-check-' +
    datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%S%fZ'))
OUT.mkdir(parents=True)
results = []


def save(name, data):
    (OUT / (name + '.json')).write_text(json.dumps(data, indent=2) + '\n')


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def run(name, active, incoming, expected=(), edges=None):
    report = {'status': 'INCOMPLETE', 'structural_ok': None,
              'semantic_ok': None, 'errors': [], 'checks_completed': []}
    if edges is not None:
        incoming = check_tree(active, edges, report)
        require(not report['errors'], name + ': unexpected F09 failure')
    before = json.dumps([active, incoming], sort_keys=True)
    check_links(active, incoming, report)
    save(name, report)
    require(before == json.dumps([active, incoming], sort_keys=True), name)
    require(report['semantic_ok'] is None, name)
    require(all(e['code'] == 'F10' for e in report['errors']), name)
    actual = sorted((e['inode'], e['field']) for e in report['errors'])
    require(actual == sorted(expected), name + ': ' + str(actual))
    require(report['status'] == ('INVALID' if expected else 'INCOMPLETE'), name)
    require(report['structural_ok'] is (False if expected else None), name)
    require(report['link_summary']['ordinary_references'] == sum(incoming.values()), name)
    results.append({'case': name, 'pass': True})
    save('results', results)
    print('PASS', name, flush=True)


def node(kind, nlink=1):
    return {'type': kind, 'nlink': nlink}


try:
    print('Logs:', OUT)
    files = [Path(__file__).resolve(), ROOT / 'tools/fsck/links.py',
             ROOT / 'tools/fsck/tree.py']
    save('manifest', {
        'baseline': subprocess.check_output(
            ['git', 'rev-parse', 'HEAD'], cwd=ROOT, text=True).strip(),
        'source_sha256': {str(p.relative_to(ROOT)):
            hashlib.sha256(p.read_bytes()).hexdigest() for p in files},
    })
    root = node(2)
    regular = node(1)
    run('root-only', {1: root}, {1: 0})
    run('single-file', {1: root, 2: regular}, {1: 0, 2: 1})
    run('subdirectory', {1: root, 2: node(2)}, {1: 0, 2: 1})
    run('last-inode', {1: root, 255: regular}, {1: 0, 255: 1})
    run('root-nlink-zero', {1: node(2, 0)}, {1: 0}, [(1, 'nlink')])
    run('root-posix-nlink', {1: node(2, 2)}, {1: 0}, [(1, 'nlink')])
    run('file-nlink-zero', {1: root, 2: node(1, 0)},
        {1: 0, 2: 1}, [(2, 'nlink')])
    run('file-nlink-two', {1: root, 2: node(1, 2)},
        {1: 0, 2: 1}, [(2, 'nlink')])
    run('max-nlink', {1: root, 2: node(1, 65535)},
        {1: 0, 2: 1}, [(2, 'nlink')])
    run('missing-name', {1: root, 2: regular},
        {1: 0, 2: 0}, [(2, 'ordinary_references')])
    run('hard-link', {1: root, 2: regular},
        {1: 0, 2: 2}, [(2, 'ordinary_references')])
    run('root-reference', {1: root}, {1: 1}, [(1, 'ordinary_references')])
    run('two-errors', {1: root, 2: node(1, 2)},
        {1: 0, 2: 2}, [(2, 'nlink'), (2, 'ordinary_references')])
    run('tree-valid', {1: root, 2: node(2), 3: regular}, None,
        edges={1: [(b'sub', 2, 2)], 2: [(b'file', 3, 2)]})
    run('tree-file-alias', {1: root, 2: regular}, None,
        [(2, 'ordinary_references')],
        edges={1: [(b'a', 2, 2), (b'b', 2, 3)]})
    run('tree-cross-directory-alias',
        {1: root, 2: node(2), 3: regular}, None,
        [(3, 'ordinary_references')],
        edges={1: [(b'sub', 2, 2), (b'a', 3, 3)], 2: [(b'b', 3, 2)]})
    require(len(results) == 16, 'unexpected case count')
    save('summary', {'result': 'PASS', 'cases': len(results),
         'scope': 'F10 standalone and F09 interface only'})
    print('F10 link regression: ALL PASS')
except Exception as error:
    save('summary', {'result': 'FAIL_OR_ENV_ERROR',
         'completed': len(results), 'error': str(error)})
    raise
