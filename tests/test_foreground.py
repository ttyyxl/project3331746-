"""Linux process/descriptor tests for B's user code, not guest FS acceptance."""
import os
import select
import subprocess
import tty
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class Foreground(unittest.TestCase):
    def test_processes(self):
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            # Only the host ABI translation uses libc headers.
            bridge = work / 'bridge.c'
            bridge.write_text(r"""
#include <unistd.h>
#include <fcntl.h>
#include <sys/wait.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>
#include <sys/stat.h>
// Never synthesize directory or process results in a host test.
ssize_t getdents(int fd, void *p, size_t n) { abort(); }
ssize_t ps(void *p, size_t n) { abort(); }
int meminfo(void *p) { abort(); }
unsigned long uptime(void) { abort(); }
int host_open(const char *p, int mode) {
    return open(p, mode ? O_CREAT|O_TRUNC|O_WRONLY : O_RDONLY, 0600);
}
int host_exec(const char *p, char **args) {
    if (strncmp(p, "/bin/", 5)) return -1;
    return execv("./command", args);
}
int host_wait(int *s) {
    int status;
    int pid = wait(&status);
    if (pid > 0) *s = WIFEXITED(status) ? WEXITSTATUS(status) : 1;
    return pid;
}
int host_mkdir(const char *p) { return mkdir(p, 0700); }
int host_fork(void) {
    static int calls;
    ++calls;
    if ((getenv("FAIL_FIRST") && calls == 1) ||
        (getenv("FAIL_SECOND") && calls == 2)) return -EAGAIN;
    return fork();
}
""")
            driver = work / 'driver.c'
            driver.write_text(r"""
#include <shell.h>
#include <ulib.h>
int main(int argc, char **argv) {
    struct script job;
    if (argc != 2) return 99;
    int parsed = sh_parse(argv[1], &job);
    if (parsed < 0) return parsed;
    int status = sh_foreground(&job);
    return wait(0) > 0 ? 98 : status;
}
""")
            flags = ['cc', '-Wall', '-Werror', '-ffunction-sections',
                     '-Wl,--gc-sections', '-fno-builtin', '-Iinclude', '-Iuser/include']
            subprocess.run(['cc', '-Wall', '-Werror', '-c', bridge, '-o', work/'abi.o'],
                           check=True)
            for target, inputs in [('shell', [driver, 'user/shell.c', 'user/foreground.c']),
                                   ('interactive', ['-DSH_FILES', '-Dsh_read=read', '-Dsh_write=write',
                                                    'user/sh.c', 'user/shell.c', 'user/foreground.c']),
                                   ('command', ['user/commands.c'])]:
                subprocess.run([*flags, '-Dopen=host_open', '-Dexec=host_exec',
                                '-Dfork=host_fork', '-Dwait=host_wait', '-Dmkdir=host_mkdir',
                                *inputs, work/'abi.o', '-o', work/target], cwd=ROOT, check=True)

            def run(line, code=0, fail=False):
                proc = subprocess.run([work/'shell', line], cwd=work, capture_output=True,
                                      env={fail: '1'} if fail else None, timeout=5)
                self.assertEqual(proc.returncode, code, proc.stderr)
                return proc.stdout

            self.assertEqual(run("echo hello > a; cat < a"), b'hello\n')
            self.assertEqual(run("cat a | wc"), b'1 1 6\n')
            run("cat a | wc", 245, "FAIL_FIRST")
            run("cat a | wc", 245, "FAIL_SECOND")
            run("cd d | cat", 234)
            run("cat a | cd d", 234)
            run("echo a >bad >b", 234)
            self.assertFalse((work/'bad').exists())
            self.assertEqual(run("echo a | wc; echo b | wc"), b'1 1 2\n1 1 2\n')
            run("cat < missing", 126)
            self.assertEqual(run("echo hi | cat | wc"), b'1 1 3\n')
            run("echo hi | cat |", 234)
            run("mkdir d; cd d; /missing", 127)
            run("rm a")
            self.assertFalse((work/'a').exists())

            # Raw terminal input: require output before sending LF after a CR.
            master, slave = os.openpty()
            try:
                tty.setraw(slave)
                with subprocess.Popen([work/'interactive'], cwd=work, stdin=slave,
                                      stdout=subprocess.PIPE, bufsize=0) as shell:
                    try:
                        def exchange(data, expected):
                            if data:
                                self.assertEqual(os.write(master, data), len(data))
                            received = b''
                            while len(received) < len(expected):
                                self.assertTrue(select.select([shell.stdout], [], [], 3)[0])
                                chunk = shell.stdout.read(len(expected)-len(received))
                                self.assertTrue(chunk)
                                received += chunk
                            self.assertEqual(received, expected)

                        exchange(b'echo firsX\x7ft\r', b'first\n')
                        exchange(b'\necho hello > ttyfile\rcat ttyfile | wc\n', b'1 1 6\n')
                        exchange(b'x'*260 + b'\recho ready\r', b'invalid line\nready\n')
                        exchange(b'echo unfinished', b'')
                        self.assertFalse(select.select([shell.stdout], [], [], .1)[0])
                        exchange(b'\n', b'unfinished\n')
                    finally:
                        shell.terminate()
                        shell.wait(timeout=3)
            finally:
                os.close(slave)
                os.close(master)
