import pathlib
import sys
import tempfile
import unittest
from tools.b_serial import drive, verdict

class Serial(unittest.TestCase):
    def test_order_and_errors(self):
        for text in ["A\nB","B\nA\n","A\nA\nB\n","A\nB\nPANIC","A\nB\nFAIL","A\n"]:
            self.assertNotEqual(verdict(text,["A","B"]),"complete")
        self.assertEqual(verdict("missing path failure preserved old image PASS\nA\r\nB\n",["A","B"]),"complete")

    def test_process(self):
        for case, want in [('ok', True), ('late', False), ('exit', False),
                           ('nonzero', False), ('timeout', False)]:
            with self.subTest(case=case), tempfile.TemporaryDirectory() as tmp:
                d = pathlib.Path(tmp)
                f = d/'serial'
                f.touch()
                code = """
import sys,time
case=sys.argv[1]
if case=='exit': sys.exit(0)
with open('serial','a') as out:
    out.write('A\\nB')
    out.flush()
    if case!='timeout': out.write('\\n')
if sys.stdin.readline()!='quit\\n': sys.exit(2)
if case=='late': open('serial','a').write('PANIC')
sys.exit(int(case=='nonzero'))
"""
                self.assertEqual(drive([sys.executable,'-c',code,case],d,f,d/'out.json',
                                       ['A','B'],.4 if case=='timeout' else 5),want)
