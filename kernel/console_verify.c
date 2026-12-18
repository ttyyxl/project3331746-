#include <kernel/proc.h>
#include <kernel/panic.h>
#include <kernel/arch.h>
#include <kernel/uart.h>
#include <kernel/uart_rx.h>
#include <kernel/console.h>
#include <kernel/uaccess.h>
#include <kernel/mm.h>
#include <uapi/errno.h>
#include <stddef.h>
#include <stdint.h>

/*
 * C Console 自验探针（CONSOLE_VERIFY=1，必须 UART_INPUT=1）。
 * 运行于 init 进程 first-run 上下文（current=init，用户地址空间已就绪），
 * 替代 arch_user_return；验证通过后回到用户态正常执行 init（INIT exit 7），
 * 完整启动链路保持可用。
 *
 * 喂字节：外部驱动 tools/console_verify_feed.py 启动 QEMU，等待
 * "CONSOLE VERIFY: FEED GO" 标记后先停 300ms（保证首次读已真正进入
 * 阻塞睡眠，验证 UART RX 中断唤醒路径），再以 32B/50ms 节奏喂
 * 300 字节 a..z 模式，随后 16 字节 0xA5 垃圾（供 EFAULT 读路径消费，
 * 不计入模式校验）。节奏喂保证 256B 环不溢出，探针最后校验
 * uart_rx_dropped()==0。
 *
 * 覆盖：构造/模式契约、模式门控、n=0、引用计数、用户 scratch 映射、
 * 300B 顺序+短读+阻塞唤醒、写 26B、读/写 EFAULT、无丢字节、关闭。
 */

#define CV_TOTAL 300U
#define CV_READ_REQ 37U     /* 小步请求，逼出短读 */
#define CV_MSG_LEN 26U
#define CV_SCRATCH_MSG_OFF 512U

static void cv_fail(const char *what)
{
    uart_puts("CONSOLE VERIFY FAIL: ");
    uart_puts(what);
    uart_puts("\n");
    panic("console verify failed");
}

_Noreturn void console_verify_probe(struct proc *p)
{
    struct file *f = 0;
    struct file *fr = 0;
    int r;

    // ---- 1. 构造与模式契约 ----
    r = file_new_console(2, &f);          // O_RDWR
    if (r != 0) cv_fail("new_console(O_RDWR) rc");
    if (f->type != FILE_TYPE_CONSOLE) cv_fail("new_console type");
    if (f->ip != 0) cv_fail("new_console ip");
    if (f->ref != 1) cv_fail("new_console ref");
    uart_puts("CONSOLE VERIFY PASS 1/10: construct O_RDWR\n");

    r = file_new_console(1, &fr);         // O_WRONLY：V1 不提供
    if (r != -EINVAL) cv_fail("new_console(O_WRONLY) rc");
    r = file_new_console(3, &fr);         // O_RDWR|O_CREAT：V1 不提供
    if (r != -EINVAL) cv_fail("new_console(mixed) rc");
    r = file_new_console(0, &fr);         // O_RDONLY
    if (r != 0 || !fr->readable || fr->writable) cv_fail("new_console(O_RDONLY)");
    uart_puts("CONSOLE VERIFY PASS 2/10: mode reject/accept\n");

    // ---- 2. 模式门控与 n=0 ----
    r = console_write(fr, "x", 1);
    if (r != -EBADF) cv_fail("ro write gate");
    r = console_read(f, 0, 0);
    if (r != 0) cv_fail("read n=0");
    r = console_write(f, 0, 0);
    if (r != 0) cv_fail("write n=0");
    uart_puts("CONSOLE VERIFY PASS 3/10: gates and n=0\n");

    // ---- 3. 引用计数 ----
    file_get(f);
    file_get(f);
    if (f->ref != 3) cv_fail("ref after get");
    file_put(f);
    if (f->ref != 2) cv_fail("ref after put");
    uart_puts("CONSOLE VERIFY PASS 4/10: refcount\n");

    // ---- 4. 用户 scratch：用户栈顶页低部（远离栈顶初始帧）----
    struct aspace *as = proc_aspace(p);
    if (!as) cv_fail("aspace");
    struct trapframe *tf = proc_trapframe(p);
    if (!tf) cv_fail("trapframe");
    uint64_t sp = tf->sp;
    uint64_t page_top = (sp + 4095UL) & ~4095UL;
    uint64_t scratch = page_top - 4096UL + 64UL;
    if (uaccess_check(as, scratch, 512UL + 128UL, U_READ | U_WRITE) != 0)
        cv_fail("scratch not mapped");
    if (copyout(as, scratch + CV_SCRATCH_MSG_OFF,
                "C-CONSOLE-WRITE: 0123456789\r\n", CV_MSG_LEN) != 0)
        cv_fail("scratch msg store");
    uart_puts("CONSOLE VERIFY PASS 5/10: user scratch mapped\n");

    // ---- 5. 阻塞读：300B 顺序 + 短读 + 中断唤醒 ----
    uart_puts("CONSOLE VERIFY: FEED GO\n");
    uint64_t total = 0;
    uint32_t short_reads = 0;
    while (total < CV_TOTAL) {
        uint32_t want = (uint32_t)(CV_TOTAL - total);
        if (want > CV_READ_REQ) want = CV_READ_REQ;
        r = console_read(f, (void *)(scratch + total), (size_t)want);
        if (r < 0) cv_fail("read rc");
        if (r == 0) cv_fail("read zero");
        if ((uint32_t)r < want) short_reads++;
        total += (uint64_t)r;
    }
    if (short_reads == 0) cv_fail("no short read observed");
    unsigned char kb[CV_TOTAL];
    if (copyin(as, kb, scratch, CV_TOTAL) != 0) cv_fail("pattern copyin");
    for (uint32_t i = 0; i < CV_TOTAL; i++) {
        if (kb[i] != (uint8_t)('a' + (i % 26))) cv_fail("pattern order");
    }
    uart_puts("CONSOLE VERIFY PASS 6/10: 300B ordered + short reads + wake\n");

    // ---- 6. 写路径：26B 用户->内核->TX ----
    r = console_write(f, (const void *)(scratch + CV_SCRATCH_MSG_OFF), CV_MSG_LEN);
    if (r != (int)CV_MSG_LEN) cv_fail("write rc");
    uart_puts("CONSOLE VERIFY PASS 7/10: write 26B\n");

    // ---- 7. EFAULT：读（环内垃圾被消费，无 offset 副作用）与写 ----
    r = console_read(f, (void *)0x12345600UL, 8);
    if (r != -EFAULT) cv_fail("read EFAULT");
    r = console_write(f, (const void *)0x12345600UL, 8);
    if (r != -EFAULT) cv_fail("write EFAULT");
    uart_puts("CONSOLE VERIFY PASS 8/10: EFAULT read/write\n");

    // ---- 8. 节奏喂应无丢字节 ----
    if (uart_rx_dropped() != 0) cv_fail("dropped nonzero");
    uart_puts("CONSOLE VERIFY PASS 9/10: no dropped bytes\n");

    // ---- 9. 关闭：引用归零即释放，无额外 close ----
    file_put(f);
    if (f->ref != 1) cv_fail("ref before close");
    file_put(fr);
    file_put(f);
    uart_puts("CONSOLE VERIFY PASS 10/10: close by final put\n");

    uart_puts("CONSOLE VERIFY: ALL PASS (10/10)\n");
    arch_user_return(p);
}
