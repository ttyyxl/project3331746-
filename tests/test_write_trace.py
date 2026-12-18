"""Host validator tests; synthetic events are not device-I/O evidence."""
import base64
import binascii
import copy
import importlib.util
import json
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location(
    'write_trace', ROOT / 'tools/check_write_trace.py')
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)

def encode(records):
    return b''.join(module.PREFIX + json.dumps(r).encode() + b'\n'
                    for r in records)

class WriteTraceTests(unittest.TestCase):
    def setUp(self):
        common = {'schema': 1, 'run_id': 'test', 'boot_id': 'boot-0'}
        data = bytes(range(256)) * 2
        self.records = [
            dict(common, seq=1, event='BOOT', git_commit='a' * 40,
                 profile='model-ordered-512', trace_version=1, disk_version=0),
            dict(common, seq=2, event='WRITE_OK', write_index=1, block=2,
                 length=512, phase='NONE', txn_id=0,
                 data_b64=base64.b64encode(data).decode(),
                 data_crc32=f'{binascii.crc32(data) & 0xffffffff:08x}'),
            dict(common, seq=3, event='MODEL_FENCE', fence_index=1,
                 after_write_index=1),
            dict(common, seq=4, event='TRACE_END',
                 success_write_count=1, event_count=4),
        ]

    def test_valid(self):
        result = module.validate(b'ordinary log\n' + encode(self.records))
        self.assertEqual(result['successful_writes'], 1)

    def test_corrupted_fields(self):
        mutations = [
            (1, 'data_crc32', '00000000'),
            (1, 'data_b64', '!' * 684),
            (1, 'block', 32768),
            (1, 'write_index', 2),
            (1, 'boot_id', 'other'),
            (1, 'seq', 99),
            (1, 'event', 'UNKNOWN'),
            (1, 'length', 511),
            (2, 'after_write_index', 0),
            (3, 'success_write_count', 0),
            (3, 'event_count', 99),
        ]
        for position, key, value in mutations:
            with self.subTest(key=key):
                records = copy.deepcopy(self.records)
                records[position][key] = value
                with self.assertRaises(ValueError):
                    module.validate(encode(records))

    def test_missing_duplicate_truncated(self):
        raw = encode(self.records)
        for name, data in [
            ('missing', encode(self.records[:1] + self.records[2:])),
            ('duplicate', encode(self.records[:2] + self.records[1:])),
            ('no_end', encode(self.records[:-1])),
            ('truncated', raw[:-8]),
            ('no_newline', raw[:-1]),
            ('after_end', raw + encode([self.records[1]])),
            ('interleaved', b'noise ' + raw),
            ('duplicate_key', raw.replace(b'"seq": 1', b'"seq": 1, "seq": 1', 1)),
        ]:
            with self.subTest(case=name):
                with self.assertRaises(ValueError):
                    module.validate(data)

    def test_write_error_rejected(self):
        records = copy.deepcopy(self.records)
        records[1] = dict(records[1], event='WRITE_ERROR', errno=110)
        with self.assertRaisesRegex(ValueError, 'WRITE_ERROR'):
            module.validate(encode(records))

if __name__ == '__main__':
    unittest.main()
