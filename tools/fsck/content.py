"""F12 primitives: use only after successful structural validation."""
from hashlib import sha256


def resolve_path(path, active, edges, parents):
    """Absolute V1 paths only. Missing names return None; wrong type is distinct."""
    if isinstance(path, str):
        path = path.encode('utf-8')
    if not isinstance(path, bytes) or not path.startswith(b'/') or len(path)>127 or bytes(1) in path:
        raise ValueError('invalid absolute V1 path')
    parts = [p for p in path.split(b'/') if p]
    if any(len(p)>27 for p in parts):
        raise ValueError('name exceeds 27 bytes')
    current = 1
    for part in parts:
        if active[current]['type'] != 2:
            raise NotADirectoryError(current)
        if part == b'.':
            continue
        if part == b'..':
            current = parents[current]
            continue
        current = next((ino for name,ino,_ in edges[current] if name == part), None)
        if current is None:
            return None
    if path.endswith(b'/') and active[current]['type'] != 2:
        raise NotADirectoryError(current)
    return current


def file_digest(data, node):
    """Hash logical bytes only, never index blocks or tail padding."""
    if node['type'] != 1:
        raise IsADirectoryError(node.get('ino'))
    size, blocks = node['size'], node['data_blocks']
    if not 0 <= size <= 69632 or len(blocks) != (size+511)//512:
        raise ValueError('invalid file mapping')
    digest = sha256()
    for i, b in enumerate(blocks):
        if not 60 <= b < 32768 or (b+1)*512 > len(data):
            raise ValueError('invalid file block')
        start = 512*b
        digest.update(data[start:start+min(512, size-i*512)])
    return digest.hexdigest()
