import os, pathlib, shutil, subprocess, tempfile, unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
PROC = ['kernel/proc.c', 'kernel/runqueue.c', 'tests/proc_kstack_host_support.c']

class Closure(unittest.TestCase):
    def exercise(self, files, marker, phase=False, locked=False):
        win = os.name == 'nt' and shutil.which('cl')
        cc = win or shutil.which('cc') or shutil.which('gcc') or shutil.which('clang')
        self.assertTrue(cc, 'requires C11 host compiler')
        with tempfile.TemporaryDirectory() as tmp:
            exe = pathlib.Path(tmp) / ('case.exe' if win else 'case')
            flags = ['/std:c11','/nologo','/Fe:'+str(exe)] if win else [
                '-std=c11','-Wall','-Wextra','-Werror','-o',str(exe)]
            prefix = '/' if win else '-'
            if 'tests/b_verify.c' in files:
                flags.append(prefix+'DB_VERIFY')
            if phase:
                flags.append(prefix+'DB_PHASE3')
            if locked:
                flags.append(prefix+'DB_EXIT_LOCKED')
            flags += [prefix+'I'+str(ROOT/d) for d in ('tests/host_include','include','user/include')]
            subprocess.run([cc,*flags,*[str(ROOT/f) for f in files]], cwd=tmp, check=True)
            result = subprocess.run([str(exe)],cwd=tmp,capture_output=True,text=True,timeout=15)
            if locked:
                self.assertEqual(result.returncode,90)
                self.assertIn(marker,result.stderr)
                return
            self.assertEqual(result.returncode,0,result.stdout+result.stderr)
            self.assertIn(marker,result.stdout)

    def test_pipe_and_mutex_errors(self):
        self.exercise(['kernel/mutex.c','kernel/pipe.c','tests/b_ipc_host.c'],'IPC host PASS')

    def test_shell(self):
        self.exercise(['user/shell.c','tests/b_shell_host.c'],'Shell host PASS')

    def test_init_reap(self):
        self.exercise(PROC+['tests/proc_exit_host_selftest.c'],'PROC_EXIT_DEFERRED_REAP_HOST_SELFTEST: PASS',True)

    def test_exit_locked(self):
        self.exercise(PROC+['kernel/mutex.c','tests/proc_sleep_host_selftest.c'],
                      'PANIC: exit while owning mutex',True,True)

    def test_scheduler_workers(self):
        self.exercise(PROC+['kernel/mutex.c','kernel/pipe.c','tests/b_verify.c',
                            'tests/b_switch_host.c'],'B-owned production runtime closure PASS',True)

    def test_mutex_handoff(self):
        self.exercise(PROC+['kernel/mutex.c','tests/proc_sleep_host_selftest.c'],'TIMED_SLEEP_MUTEX_HOST_SELFTEST: PASS',True)
