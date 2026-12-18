"""Validate A's startup block trace. Does not reconstruct disk images."""
import argparse
import base64
import binascii
import json
import re
from pathlib import Path

PREFIX = b'@@LITHE1 '

def require(ok, message):
    if not ok:
        raise ValueError(message)

def integer(value, minimum=0):
    return type(value) is int and minimum <= value <= 0xffffffffffffffff

def validate(raw, sector_count=32768):
    require(integer(sector_count, 1), 'invalid sector count')
    records = []
    for line in raw.splitlines(keepends=True):
        if PREFIX not in line:
            continue
        require(line.startswith(PREFIX), 'interleaved trace prefix')
        require(line.endswith(b'\n'), 'unterminated trace line')
        line = line.rstrip(b'\r\n')
        require(len(line) <= 1536, 'trace line too long')
        def unique_pairs(pairs):
            obj = {}
            for key, value in pairs:
                require(key not in obj, 'duplicate JSON key')
                obj[key] = value
            return obj
        record = json.loads(line[len(PREFIX):],
                            object_pairs_hook=unique_pairs)
        require(type(record) is dict, 'event is not an object')
        records.append(record)

    require(len(records) >= 2, 'missing BOOT/TRACE_END')
    first = records[0]
    for key in ('run_id', 'boot_id'):
        require(type(first.get(key)) is str and
                re.fullmatch(r'[A-Za-z0-9_.-]{1,63}', first[key]),
                'invalid ' + key)
    writes = fences = 0
    ended = False
    for position, r in enumerate(records, 1):
        require(not ended, 'event after TRACE_END')
        require(type(r.get('schema')) is int and r['schema'] == 1,
                'invalid schema')
        require(type(r.get('seq')) is int and r['seq'] == position,
                'noncontiguous seq')
        require(r.get('run_id') == first['run_id'] and
                r.get('boot_id') == first['boot_id'], 'mixed run/boot')
        event = r.get('event')
        if event == 'BOOT':
            require(position == 1, 'duplicate/late BOOT')
            require(r.get('profile') == 'model-ordered-512',
                    'unsupported profile')
            require(type(r.get('trace_version')) is int and
                    r['trace_version'] == 1, 'unsupported trace version')
            require(type(r.get('git_commit')) is str and
                    re.fullmatch(r'[0-9a-f]{40}', r['git_commit']),
                    'invalid commit')
            require(integer(r.get('disk_version')), 'invalid disk version')
        else:
            require(position != 1, 'first event must be BOOT')
            if event == 'WRITE_OK':
                writes += 1
                require(type(r.get('write_index')) is int and
                        r['write_index'] == writes, 'invalid write_index')
                require(integer(r.get('block')) and
                        r['block'] < sector_count, 'block out of range')
                require(type(r.get('length')) is int and
                        r['length'] == 512, 'invalid write length')
                require(r.get('phase') == 'NONE' and
                        type(r.get('txn_id')) is int and r['txn_id'] == 0,
                        'transaction context not supported by this validator')
                encoded = r.get('data_b64')
                require(type(encoded) is str and len(encoded) == 684,
                        'invalid Base64 length')
                data = base64.b64decode(encoded, validate=True)
                require(len(data) == 512 and
                        base64.b64encode(data).decode() == encoded,
                        'noncanonical Base64')
                require(r.get('data_crc32') ==
                        f'{binascii.crc32(data) & 0xffffffff:08x}',
                        'CRC mismatch')
            elif event == 'WRITE_ERROR':
                raise ValueError('WRITE_ERROR: I/O uncertainty; trace unusable')
            elif event == 'MODEL_FENCE':
                fences += 1
                require(type(r.get('fence_index')) is int and
                        r['fence_index'] == fences, 'invalid fence_index')
                require(type(r.get('after_write_index')) is int and
                        r['after_write_index'] == writes,
                        'invalid fence write boundary')
            elif event == 'TRACE_END':
                require(type(r.get('success_write_count')) is int and
                        r['success_write_count'] == writes,
                        'invalid final write count')
                require(type(r.get('event_count')) is int and
                        r['event_count'] == position, 'invalid event count')
                ended = True
            else:
                raise ValueError('unsupported event')
    require(ended, 'missing TRACE_END')
    return {'result': 'PASS', 'events': len(records),
            'successful_writes': writes, 'fences': fences,
            'run_id': first['run_id'], 'boot_id': first['boot_id']}

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('--sectors', type=int, default=32768)
    args = parser.parse_args()
    try:
        result = validate(args.log.read_bytes(), args.sectors)
    except OSError as error:
        print(json.dumps({'result': 'ENV_ERROR', 'error': str(error)}))
        return 2
    except (ValueError, TypeError, KeyError, UnicodeError) as error:
        print(json.dumps({'result': 'TRACE_INVALID', 'error': str(error)}))
        return 1
    print(json.dumps(result))
    return 0

if __name__ == '__main__':
    raise SystemExit(main())
