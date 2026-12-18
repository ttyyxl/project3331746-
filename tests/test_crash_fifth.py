import base64
import sys
import unittest

sys.path.insert(0, 'tools/crash')
from core import validate_ops, metrics
from batch import verdict
from scenarios import scenario


def journal(op):
    i = op['op_id']
    def write(phase, block, data=b'x'):
        return dict(event='WRITE_OK', txn_id=i, phase=phase, block=block,
                    data_b64=base64.b64encode(data*512).decode())
    fence = dict(event='MODEL_FENCE')
    return [dict(event='OP_BEGIN', op_id=i, op=op['op'], path='/probe', length=len(op['data'])),
            dict(event='TX_BEGIN', op_id=i, txn_id=i, reserve=4),
            write('LOG_PAYLOAD',4), write('LOG_DESC',3), fence,
            write('LOG_COMMIT',2), fence, dict(event='TX_COMMITTED',txn_id=i),
            write('HOME_INSTALL',60), fence, write('LOG_CLEAR',2,b'\0'), fence,
            dict(event='TX_CLEAN',txn_id=i),
            dict(event='OP_END',op_id=i,return_value=op['return_value'])]


class Fifth(unittest.TestCase):
    def test_boundaries(self):
        cfg,_ = scenario('mkdir','test')
        events = journal(cfg['operations'][0])
        validate_ops(events,cfg,'log')
        for i in range(len(events)):
            with self.subTest(missing=i), self.assertRaises(ValueError):
                validate_ops(events[:i]+events[i+1:],cfg,'log')
        for i,changes in [(2,dict(block=20)),(3,dict(block=4)),
                          (8,dict(data_b64=events[10]['data_b64'])),
                          (10,dict(data_b64=events[5]['data_b64']))]:
            with self.subTest(index=i), self.assertRaises(ValueError):
                validate_ops(events[:i]+[dict(events[i],**changes)]+events[i+1:],cfg,'log')

    def test_recovery_during_workload(self):
        cfg,_ = scenario('mkdir','test')
        events = journal(cfg['operations'][0])
        events.insert(2,dict(event='RECOVERY_BEGIN',commit_state='empty'))
        with self.assertRaises(ValueError):
            validate_ops(events,cfg,'log')

    def test_counts_and_direct(self):
        cfg,_ = scenario('create','test')
        events = []
        for op in cfg['operations']:
            seq = journal(op)
            events += [seq[0],dict(seq[8],phase='DIRECT_HOME'),seq[-1]]
        validate_ops(events,cfg,'no-log')
        stats = metrics(events)
        self.assertEqual(stats['logical_bytes_written'],3)
        self.assertEqual(stats['write_amplification'],1024/3)
        self.assertEqual(stats['committed_txns'],0)
        with self.assertRaises(ValueError):
            validate_ops(events,cfg,'log')

    def test_checker_crash(self):
        for code in (-9,0,124):
            self.assertEqual(verdict(code,dict(structural_ok=False)),'ENV_ERROR')
