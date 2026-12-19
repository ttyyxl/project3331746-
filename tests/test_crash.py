import json
import tempfile
import unittest
from pathlib import Path
from tools.crash.core import parse, PREFIX, write_image

ROOT = Path(__file__).resolve().parents[1]
trace = ROOT / 'docs/evidence/B/phase4/trace.txt'


class Capture(unittest.TestCase):
    def test_sparse_image_preserves_holes_and_tail(self):
        with tempfile.TemporaryDirectory() as d:
            image = Path(d) / "cut.img"
            data = bytes(65535) + b"AB" + bytes(131072)
            write_image(image, data)
            self.assertEqual(image.read_bytes(), data)
            with self.assertRaises(FileExistsError):
                write_image(image, b"")
            self.assertEqual(image.read_bytes(), data)

    def test_real(self):
        self.assertEqual(len(parse(trace,disk_version=0)[1]),12)

    def test_raw_is_not_v1(self):
        with self.assertRaises(ValueError):
            parse(trace)

    def test_damage(self):
        records = [json.loads(x[len(PREFIX):]) for x in trace.read_bytes().splitlines()
                   if x.startswith(PREFIX)]
        with tempfile.TemporaryDirectory() as d:
            p = Path(d)/'trace'
            for field, value in dict(seq=1,write_index=2,block=32768,data_b64='!',
                                     data_crc32='0',boot_id='x',event='WRITE_ERROR').items():
                events = records.copy()
                events[1] = dict(records[1],**{field:value})
                p.write_bytes(b''.join(PREFIX+json.dumps(e).encode()+b'\n' for e in events))
                with self.subTest(field=field), self.assertRaises(ValueError):
                    parse(p,disk_version=0)
            p.write_bytes(trace.read_bytes().split(b'"TRACE_END"')[0])
            with self.assertRaises(ValueError):
                parse(p,disk_version=0)
