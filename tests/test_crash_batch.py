import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0,str(Path('tools/crash').resolve()))
from batch import oracle, recovery, verdict, save, load


class Batch(unittest.TestCase):
    def test_commit_prefix(self):
        events = [dict(event='WRITE_OK',phase='LOG_DESC'),
                  dict(event='WRITE_OK',phase='LOG_COMMIT',txn_id=7,write_index=2),
                  dict(event='TX_COMMITTED',txn_id=7)]
        states = [{'/a':{'exists':False}},{'/a':{'exists':True,'type':'dir'}}]
        decisions = oracle(events,states,'log')
        self.assertEqual([d['allowed_states'] for d in decisions],[[states[0]],[states[0]],[states[1]]])
        with self.assertRaises(ValueError):
            oracle(events[:-1],states,'log')
        self.assertEqual(oracle([dict(event='WRITE_OK',phase='DIRECT_HOME')]*2+[dict(event='OP_END',after_write_index=2)],states,'no-log')[1]['allowed_states'],states)

    def test_recovery_only(self):
        events = [dict(event=e) for e in ['BOOT','RECOVERY_BEGIN','RECOVERY_END','TRACE_END']]
        with self.assertRaises(ValueError):
            recovery(events)
        events[1]['commit_state']='empty'
        events[2].update(result=0,replayed_blocks=0)
        self.assertIs(recovery(events),events[-2])
        events.insert(2,dict(event='WRITE_OK',phase='DIRECT_HOME'))
        with self.assertRaises(ValueError):
            recovery(events)

    def test_checker(self):
        r = dict(structural_ok=True,semantic_checked=True,semantic_ok=True)
        self.assertEqual(verdict(0,r),'PASS')
        self.assertEqual(verdict(0,{}),'ENV_ERROR')
        self.assertEqual(verdict(1,dict(r,semantic_ok=False)),'SEMANTIC_FAIL')
        self.assertEqual(verdict(1,dict(structural_ok=False)),'STRUCT_FAIL')
        self.assertEqual(verdict(3,r),'RECOVERY_FAIL')

    def test_missing_counted(self):
        with tempfile.TemporaryDirectory() as tmp:
            d = Path(tmp)
            save(d/'manifest.json',dict(requested=3,run_id='r',scenario='s',mode='log'))
            for i,status in enumerate(['TIMEOUT','IO_UNCERTAIN']):
                folder = d/'r'/'s'/f'cut-{i}'
                folder.mkdir(parents=True)
                save(folder/'result.json',dict(status=status,scenario='s',cut_index=i,
                    structural_ok=status=='PASS',semantic_ok=status=='PASS',fsck_exit=0 if status=='PASS' else None))
            cmd = [sys.executable,'tools/crash/report.py','--input',d,'--output',d/'report']
            self.assertEqual(subprocess.call(cmd,timeout=5),2)
            summary = load(d/'report'/'summary.json')
            self.assertEqual(summary['counts']['TIMEOUT'],1)
            self.assertEqual(summary['denominator'],2)
            self.assertEqual(summary['counts']['ENV_ERROR'],1)

    def test_timeout_retained(self):
        from unittest.mock import patch
        from batch import sample, sha
        with tempfile.TemporaryDirectory() as tmp:
            d = Path(tmp)
            base = d/'base'
            base.write_bytes(bytes(512))
            m = dict(scenario='create',kernel=str(base),kernel_sha256=sha(base),
                     mode='log',workload_sha256='test',run_id='t')
            with patch('batch.boot',side_effect=TimeoutError):
                self.assertEqual(sample(d/'case',base,sha(base),{},m,0,1),'TIMEOUT')
            self.assertEqual(load(d/'case'/'result.json')['status'],'TIMEOUT')
            self.assertEqual(base.read_bytes(),bytes(512))
