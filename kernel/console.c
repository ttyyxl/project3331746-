#include <kernel/fs.h>
#include <kernel/console.h>
#include <kernel/uart_rx.h>
#include <kernel/uart.h>
#include <kernel/proc.h>
#include <kernel/uaccess.h>
#include <uapi/errno.h>
#include <limits.h>
#include <stddef.h>
#include <stdint.h>

/* Console 读弹跳缓冲：A 的 RX 环容量为 256，一次最多取满整环。 */
#define CONSOLE_RX_BOUNCE 256U
/* Console 写短段：每段 copy-in 后整段输出；单 hart 下短段不可抢占（契约 8.1）。 */
#define CONSOLE_TX_SEG 128U

int file_new_console(uint32_t mode, struct file **out)
{
    if (!out) return -EINVAL;
    // V1 只接受两种模式：0=O_RDONLY 仅输入；2=O_RDWR 输入+输出。
    // O_WRONLY(1) 与其他位组合一律拒绝（B 需输出时用 O_RDWR）。
    if (mode != 0 && mode != 2) return -EINVAL;
    struct file *f = file_alloc();
    if (!f) return -ENOMEM;
    f->type = FILE_TYPE_CONSOLE;
    f->readable = 1;
    f->writable = (mode == 2) ? 1 : 0;
    *out = f;
    return 0;
}

int console_read(struct file *f, void *ubuf, size_t n)
{
    if (!f || f->type != FILE_TYPE_CONSOLE || !f->readable) return -EBADF;
    if (n == 0) return 0;
    if (!ubuf || n > (size_t)INT_MAX) return -EINVAL;
    struct proc *p = proc_current();
    if (!p) return -EPERM;
    struct aspace *as = proc_aspace(p);
    if (!as) return -EPERM;

    unsigned char kb[CONSOLE_RX_BOUNCE];
    size_t want = n;
    if (want > sizeof(kb)) want = sizeof(kb);
    /* 此处未持任何 file/inode/FS/buffer 锁：Console 层不跨阻塞读持有
     * io_mutex（契约 5.2/8.1），满足 A 的"调用阻塞读取前必须释放所持锁"。
     * uart_read 内部以 A 的 rx_lock（自旋锁，睡眠唤醒协议）阻塞，
     * 由 UART RX 中断唤醒。
     * V1 交互读语义：有数据即可返回（支持短读），环空阻塞。调用方
     * （B Shell）按返回值累加；不替调用方"凑满 n"。 */
    int r = uart_read(kb, want);
    if (r < 0) return r;
    // 用户复制由 Console 层负责：整段 copyout，失败返回 -EFAULT。
    int c = copyout(as, (uint64_t)ubuf, kb, (size_t)r);
    return (c < 0) ? c : r;
}

int console_write(struct file *f, const void *ubuf, size_t n)
{
    if (!f || f->type != FILE_TYPE_CONSOLE || !f->writable) return -EBADF;
    if (n == 0) return 0;
    if (!ubuf || n > (size_t)INT_MAX) return -EINVAL;
    struct proc *p = proc_current();
    if (!p) return -EPERM;
    struct aspace *as = proc_aspace(p);
    if (!as) return -EPERM;

    unsigned char kb[CONSOLE_TX_SEG];
    uint64_t uva = (uint64_t)ubuf;
    size_t done = 0;
    while (done < n) {
        size_t want = n - done;
        if (want > sizeof(kb)) want = sizeof(kb);
        // 用户复制由 Console 层负责：先整段 copyin 校验+取数，再输出该段。
        int c = copyin(as, kb, uva + done, want);
        if (c < 0) return (done > 0) ? (int)done : c;
        for (size_t i = 0; i < want; i++) uart_putc((char)kb[i]);
        done += want;
    }
    return (int)done;
}
