"""Host-only event fixtures exercise replay from the selected cut, without a guest."""
import base64
import json
import sys
import tempfile
import unittest
import zlib
from pathlib import Path

sys.path.insert(0,str(Path('tools/crash').resolve()))
from core import PREFIX, SIZE, prefixes, sha, parse
from batch import recovery


class RecoveryPrefixes(unittest.TestCase):
    def test_second_crash_uses_cut(self):
        with tempfile.TemporaryDirectory() as tmp:
            d = Path(tmp)
            cut = d/'cut'
            cut.write_bytes(b'C'*512+bytes(SIZE-512))
            data = b'R'*512
            events = [
                dict(event='BOOT',trace_version=1,disk_version=1,git_commit='test',profile='model-ordered-512'),
                dict(event='RECOVERY_BEGIN',commit_state='valid'),
                dict(event='WRITE_OK',write_index=1,length=512,block=32767,phase='RECOVERY_HOME',
                     txn_id=4,data_b64=base64.b64encode(data).decode(),data_crc32=f'{zlib.crc32(data):08x}'),
                dict(event='MODEL_FENCE',fence_index=1,after_write_index=1),
                dict(event='WRITE_OK',write_index=2,length=512,block=2,phase='RECOVERY_CLEAR',
                     txn_id=4,data_b64=base64.b64encode(bytes(512)).decode(),data_crc32=f'{zlib.crc32(bytes(512)):08x}'),
                dict(event='MODEL_FENCE',fence_index=2,after_write_index=2),
                dict(event='RECOVERY_END',replayed_blocks=1,result=0,after_write_index=2),
                dict(event='TRACE_END',event_count=8,success_write_count=2)]
            trace = d/'serial'
            trace.write_bytes(b''.join(PREFIX+json.dumps(dict(e,seq=i,schema=1,boot_id='b',
                                   run_id='r')).encode()+b'\n' for i,e in enumerate(events,1)))
            self.assertEqual(recovery(parse(trace)[0])['replayed_blocks'],1)
            out = d/'second'
            prefixes(cut,trace,out,sha(cut))
            self.assertEqual(sha(cut),sha(out/'cut-0.img'))
            self.assertEqual((out/'cut-1.img').read_bytes(),b'C'*512+bytes(SIZE-1024)+data)
            self.assertEqual(sha(out/'cut-1.img'),sha(out/'cut-2.img'))
            with self.assertRaises(FileExistsError):
                prefixes(cut,trace,out,sha(cut))
            with self.assertRaises(ValueError):
                prefixes(cut,trace,d/'bad','wrong')
