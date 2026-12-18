import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch
sys.path.insert(0,'tools/crash')
from core import validate_ops, load, save, sha, verify_disk, SIZE
from scenarios import NAMES, scenario
from report import summarize
import batch


class Third(unittest.TestCase):
    def test_six_specs(self):
        for name in NAMES:
            path = Path('tests/workloads')
            cfg = load(path/(name+'.json'))
            self.assertEqual(scenario(name,cfg['base_image_sha256']),
                             (cfg,load(path/(name+'.expect.json'))))
            events = []
            for op in cfg['operations']:
                i = op['op_id']
                events.extend([dict(event='OP_BEGIN',op_id=i,op=op['op'],path='/probe',length=len(op['data'])),
                               dict(event='TX_BEGIN',op_id=i,txn_id=i,reserve=4),
                               dict(event='WRITE_OK',txn_id=i,phase='LOG_COMMIT',block=2),
                               dict(event='MODEL_FENCE'),
                               dict(event='TX_COMMITTED',txn_id=i),dict(event='TX_CLEAN',txn_id=i),
                               dict(event='OP_END',op_id=i,return_value=op['return_value'])])
            validate_ops(events,cfg,'log')
            for altered in [[e for e in events if e['event']!='MODEL_FENCE'],events[:-1],events+events,[events[0]]+events,
                            [events[0],dict(events[1],op_id=0)]+events[2:],
                            events[:-1]+[dict(events[-1],return_value=-5)]]:
                with self.assertRaises(ValueError):
                    validate_ops(altered,cfg,'log')

    def test_untraced(self):
        with tempfile.TemporaryDirectory() as d:
            base=Path(d)/'base'
            base.write_bytes(bytes(SIZE))
            with self.assertRaises(ValueError):
                verify_disk(base,[(1,b'x'*512)],base)

    def test_changed_cut(self):
        with tempfile.TemporaryDirectory() as d:
            base=Path(d)/'base'
            base.write_bytes(b'changed')
            m=dict(scenario='create',kernel=str(base),kernel_sha256=sha(base))
            with patch('batch.boot') as boot:
                self.assertEqual(batch.sample(Path(d)/'case',base,'wrong',{},m,0,1),'ENV_ERROR')
                boot.assert_not_called()

    def test_corrupt_result(self):
        with tempfile.TemporaryDirectory() as d:
            root=Path(d)
            save(root/'manifest.json',dict(requested=2,mode='log',scenario='create',run_id='r'))
            for i,raw in enumerate(['{"status":"PASS"}','{']):
                f=root/'r'/'create'/f'cut-{i}'
                f.mkdir(parents=True)
                (f/'result.json').write_text(raw)
            self.assertEqual(summarize(root,root/'report'),2)
            self.assertEqual(load(root/'report'/'summary.json')['counts']['ENV_ERROR'],2)
