import sys
import tempfile
import unittest
import base64
from pathlib import Path
sys.path.insert(0,'tools/crash')
from batch import save, load, recovery
from report import summarize
from core import validate_ops


class Fourth(unittest.TestCase):
    def test_no_boot_is_not_acceptance(self):
        with tempfile.TemporaryDirectory() as d:
            root=Path(d)
            save(root/'manifest.json',dict(requested=1,mode='log',scenario='s',run_id='r'))
            f=root/'r/s/cut-0'
            f.mkdir(parents=True)
            save(f/'result.json',dict(status='PASS',cut_index=0,scenario='s',
                 structural_ok=True,semantic_ok=True,fsck_exit=0))
            self.assertEqual(summarize(root,root/'report'),2)
            self.assertEqual(load(root/'report/summary.json')['counts']['PASS'],0)

    def test_recovery_sequence(self):
        begin=dict(event='RECOVERY_BEGIN',commit_state='valid')
        end=dict(event='RECOVERY_END',result=0,replayed_blocks=1)
        home=dict(event='WRITE_OK',phase='RECOVERY_HOME',block=60,txn_id=1)
        clear=dict(event='WRITE_OK',phase='RECOVERY_CLEAR',block=2,txn_id=1,
                   data_b64=base64.b64encode(bytes(512)).decode())
        fence=dict(event='MODEL_FENCE')
        def run(writes,state='valid'):
            return recovery([dict(event='BOOT'),dict(begin,commit_state=state),*writes,end,
                             dict(event='TRACE_END')])
        self.assertIs(run([home,fence,clear,fence]),end)
        for wrong in [[home,fence,dict(clear,data_b64=None),fence],
                      [],[home],[home,clear,fence],[home,fence,clear],
                      [home,home,fence,clear,fence],[dict(home,block=2),fence,clear,fence],
                      [home,fence,dict(clear,block=3),fence],[clear,fence,home,fence]]:
            with self.subTest(wrong=wrong),self.assertRaises(ValueError):
                run(wrong)
        with self.assertRaises(ValueError):
            run([home,fence,clear,fence],'empty')

    def test_no_log_mutation_requires_write(self):
        op=dict(op_id=1,op='create',path='/probe',data='',return_value=0)
        events=[dict(op,event='OP_BEGIN',length=0),dict(event='OP_END',op_id=1,return_value=3)]
        with self.assertRaises(ValueError):
            validate_ops(events,dict(operations=[op]),'no-log')

    def test_interrupted_suite(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            save(root/'plan.json',dict(scenarios=['create','append']))
            self.assertEqual(summarize(root,root/'report'),2)
            self.assertEqual(len(load(root/'report/summary.json')['incomplete_suites']),4)
