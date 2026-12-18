"""Draft A4 F12 oracle, evaluated only after complete structural checks."""
import json
import re

if __package__:
    from .content import resolve_path, file_digest
else:
    from content import resolve_path, file_digest


def unique(pairs):
    obj = {}
    for k, v in pairs:
        if k in obj:
            raise ValueError('duplicate key: '+repr(k))
        obj[k] = v
    return obj


def parse_expect(text):
    obj = json.loads(text, object_pairs_hook=unique)
    if type(obj) is not dict or set(obj) != {'schema','allowed_states'} or type(obj['schema']) is not int or obj['schema'] != 1:
        raise ValueError('expected schema 1 and allowed_states')
    states = obj['allowed_states']
    if type(states) is not list or not states:
        raise ValueError('expected nonempty list of states')
    for state in states:
        if type(state) is not dict or not state:
            raise ValueError('empty or invalid state')
        for path, rule in state.items():
            raw = path.encode('utf-8')
            if (not raw.startswith(b'/') or len(raw)>127 or bytes(1) in raw or
                    (raw != b'/' and any(p in (b'',b'.',b'..') or len(p)>27 for p in raw.split(b'/')[1:]))):
                raise ValueError('expected canonical absolute path: '+repr(path))
            if type(rule) is not dict or type(rule.get('exists')) is not bool:
                raise ValueError('expected exists boolean')
            if 'type' in rule and rule['type'] not in ('file','dir'):
                raise ValueError('unknown file type')
            fields = {'exists'}
            if rule['exists']:
                fields.add('type')
                if rule.get('type') == 'file':
                    fields.update(('size','sha256'))
            if set(rule) != fields:
                raise ValueError('missing or unsupported fields at '+path)
            if 'size' in rule:
                if type(rule['size']) is not int or not 0 <= rule['size'] <= 69632:
                    raise ValueError('invalid size')
                if type(rule['sha256']) is not str or not re.fullmatch('[0-9a-f]{64}',rule['sha256']):
                    raise ValueError('invalid SHA256')
        if state.keys() != states[0].keys():
            raise ValueError('all states must cover identical paths')
    return states


def evaluate(data, active, edges, parents, states):
    observed = {}
    for path in states[0]:
        try:
            ino = resolve_path(path, active, edges, parents)
        except NotADirectoryError:
            observed[path] = {'error':'NOT_DIRECTORY'}
            continue
        if ino is None:
            observed[path] = {'exists':False}
        elif active[ino]['type'] == 2:
            observed[path] = {'exists':True, 'type':'dir'}
        else:
            node = active[ino]
            observed[path] = dict(exists=True, type='file', size=node['size'], sha256=file_digest(data,node))
    failures = []
    for index, state in enumerate(states):
        for path, rule in state.items():
            if observed[path] != rule:
                failures.append(dict(code='F12', state_index=index, path=path, expected=rule,
                                     actual=observed[path], message='path does not match allowed state'))
                break
        else:
            return dict(semantic_checked=True,semantic_ok=True,matched_state=index,errors=[])
    return dict(semantic_checked=True,semantic_ok=False,matched_state=None,errors=failures)
