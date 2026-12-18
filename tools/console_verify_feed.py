#!/usr/bin/env python3
"""C Console 自验的 QEMU 驱动。

前置：已构建
    make MODE=normal UART_INPUT=1 CONSOLE_VERIFY=1

本脚本按 Makefile run 目标相同的参数（normal 模式，无磁盘）启动 QEMU，
等待内核输出 "CONSOLE VERIFY: FEED GO" 标记后：
  1) 先停 0.3s，保证内核首次读已真正进入阻塞睡眠（验证中断唤醒路径）；
  2) 以 32B/0.05s 节奏喂 300 字节 'a'+(i%26) 模式（保证 256B 环不溢出）；
  3) 再喂 16 字节 0xA5 垃圾（供内核 EFAULT 读路径消费，不参与模式校验）；
  4) 日志增量落盘；出现 ALL PASS / FAIL / Panic 后等 3s 收尾即退出
     （内核常驻不退出，不依赖 QEMU 自行结束）。

退出码：0 = 完整喂入且日志含 "CONSOLE VERIFY: ALL PASS"；1 = 其他。
用法：python3 -u tools/console_verify_feed.py <log_path> [qemu] [内核路径] [磁盘]
磁盘缺省为 base.img（bc-* 模式内核启动要求块设备存在，需先 mkfs）。
"""
import os
import shutil
import subprocess
import sys
import time

MARKER = b"CONSOLE VERIFY: FEED GO"
FAIL_MARKS = (b"CONSOLE VERIFY FAIL", b"Panic", b"PANIC")
PASS_MARK = b"CONSOLE VERIFY: ALL PASS"
TOTAL = 300
CHUNK = 32
DELAY = 0.05
JUNK = 16
JUNK_DELAY = 0.005
DEADLINE = 180.0
TAIL_WAIT = 3.0


def payload(i: int) -> int:
    return 0x61 + (i % 26)  # 'a' + i%26，与内核侧校验一致


def main() -> int:
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    log_path = sys.argv[1]
    qemu = sys.argv[2] if len(sys.argv) > 2 else shutil.which("qemu-system-riscv64")
    kernel = sys.argv[3] if len(sys.argv) > 3 else os.path.join("build", "normal", "kernel.elf")
    disk = sys.argv[4] if len(sys.argv) > 4 else "base.img"
    if not qemu:
        print("qemu-system-riscv64 not found", file=sys.stderr, flush=True)
        return 2
    cmd = [qemu, "-machine", "virt", "-bios", "default", "-m", "128M",
           "-smp", "1", "-nographic", "-kernel", kernel,
           "-global", "virtio-mmio.force-legacy=false",
           "-drive", "file=%s,if=none,format=raw,id=hd0" % disk,
           "-device", "virtio-blk-device,drive=hd0"]
    print("feed cmd: %s" % " ".join(cmd), flush=True)
    print("feed kernel: %s size=%d mtime=%.0f"
          % (kernel, os.path.getsize(kernel), os.path.getmtime(kernel)), flush=True)
    proc = subprocess.Popen(cmd, stdin=subprocess.PIPE,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    out = bytearray()
    fh = open(log_path, "wb")
    fed = False
    decided = False   # 已见 ALL PASS / FAIL
    feed_done_at = 0.0
    rc = 1
    try:
        start = time.time()
        while True:
            if time.time() - start > DEADLINE:
                print("TIMEOUT", file=sys.stderr, flush=True)
                break
            b = proc.stdout.read(1)
            if not b and proc.poll() is not None:
                break  # QEMU 已退出
            if b:
                out += b
                fh.write(b)
                fh.flush()
                if not fed and MARKER in out:
                    time.sleep(0.3)  # 保证内核首次读已阻塞
                    print("feed: marker seen, writing %d bytes" % TOTAL,
                          flush=True)
                    for i in range(TOTAL):
                        proc.stdin.write(bytes([payload(i)]))
                        if (i + 1) % CHUNK == 0:
                            time.sleep(DELAY)
                    proc.stdin.flush()
                    print("feed: %d bytes flushed" % TOTAL, flush=True)
                    for _ in range(JUNK):
                        proc.stdin.write(b"\xa5")
                        time.sleep(JUNK_DELAY)
                    proc.stdin.flush()
                    fed = True
                    feed_done_at = time.time()
                    print("feed: done at t=%.1f" % (time.time() - start),
                          flush=True)
            for mark in FAIL_MARKS:
                if mark in out:
                    decided = True
                    break
            if PASS_MARK in out:
                decided = True
            if decided and time.time() - feed_done_at > TAIL_WAIT:
                break
    finally:
        try:
            proc.stdin.close()
        except Exception:
            pass
        try:
            proc.terminate()
            rc = proc.wait(timeout=10)
        except Exception:
            proc.kill()
            rc = -1
        fh.close()
    ok = fed and (PASS_MARK in out) and not any(m in out for m in FAIL_MARKS)
    print("console-feed ok=%s qemu_rc=%s fed=%s log=%s" % (ok, rc, fed, log_path),
          flush=True)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
