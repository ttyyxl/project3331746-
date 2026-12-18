import pathlib, shutil, subprocess, tempfile, unittest
ROOT = pathlib.Path(__file__).resolve().parents[1]
class UartRxHostTests(unittest.TestCase):
    def test_ring_short_read_wrap_overflow_and_wait_protocol(self):
        cc = shutil.which("cc") or shutil.which("gcc")
        if not cc: self.skipTest("host C compiler unavailable")
        with tempfile.TemporaryDirectory() as d:
            exe = str(pathlib.Path(d) / "uart-rx-test")
            subprocess.run([cc, "-std=c11", "-Wall", "-Wextra", "-Werror",
                "-DUART_RX_HOST_TEST", "-I"+str(ROOT / "include"),
                str(ROOT / "kernel/uart_rx.c"),
                str(ROOT / "tests/uart_rx_host_selftest.c"), "-o", exe], check=True)
            r = subprocess.run([exe], capture_output=True, text=True)
            self.assertEqual(r.returncode, 0, r.stdout+r.stderr)
            self.assertIn("UART_RX_HOST: PASS", r.stdout)
