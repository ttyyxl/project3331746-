/* B/C fixed-source integration probe. No user filesystem workload is run. */
#include <kernel/arch.h>
#include <kernel/block.h>
#include <kernel/boot_config.h>
#include <kernel/buf.h>
#include <kernel/console.h>
#include <kernel/fd.h>
#include <kernel/fs.h>
#include <kernel/mm.h>
#include <kernel/panic.h>
#include <kernel/trace.h>
#include <kernel/uart.h>
#include <uapi/abi.h>
#include <uapi/errno.h>
#include "../kernel/proc_internal.h"
#include "../kernel/boot_p4.h"
#include "../kernel/fs_mount_b.h"
#include "../kernel/console_io_b.h"

void kernel_paging_selftest(void);
static int fail_at, calls;
extern int __real_file_new_console(uint32_t, struct file **);
int __wrap_file_new_console(uint32_t mode, struct file **out)
{
    if (fail_at && ++calls == fail_at) return -ENOMEM;
    return __real_file_new_console(mode, out);
}
/* User traps are never entered by this boot-only probe. */
void syscall_dispatch(struct trapframe *tf) { (void)tf; panic("unexpected syscall"); }
void init_boot_ecall(struct proc *p, const struct trapframe *tf)
{ (void)p; (void)tf; panic("unexpected user entry"); }
void init_process_exit_trace(int32_t status) { (void)status; }
void kernel_main(uint64_t hart, uint64_t dtb)
{
    if (hart) panic("B48 hart");
    arch_trap_init();
    page_init(dtb);
    kernel_paging_selftest();
    struct boot_config config;
    if (boot_config_read(&config) || !config.configured) panic("B48 config");
    trace_begin(config.run_id, config.boot_id, B_TRACE_REV, 1);
    proc_init();
    if (block_init()) panic("B48 block");
    binit();
    if (b_fs_mount_legacy()) panic("B48 fs_init");
    mutex_assert_boot_released();
#ifdef B48_MAKE_TX
    if (fs_mkdir("/probe")) panic("B48 mkdir");
    trace_end();
    uart_puts("B48_TRANSACTION: PASS\n");
    for (;;) __asm__ volatile("wfi");
#endif
    struct inode *root = fs_root();
    if (!root || !fs_isdir(root)) panic("B48 root");
    int refs = root->ref;
    uint64_t pages = page_free_count();
    struct proc *p = 0;
    if (proc_reserve_slot(&p) || proc_init_cwd(p)) panic("B48 cwd");
    if (root->ref != refs + 1) panic("B48 cwd ref");
    if (proc_chdir(p, "/") || proc_chdir(p, "/missing") != -ENOENT ||
        root->ref != refs + 1) panic("B48 chdir rollback");
    for (int i = 1; i <= 3; ++i) {
        fail_at = i; calls = 0;
        if (fd_install_console(p) != -ENOMEM) panic("B48 injection");
        for (int fd = 0; fd < NOFILE; ++fd)
            if (p->fds[fd]) panic("B48 rollback");
    }
    fail_at = 0;
    for (int i = 0; i < 40; ++i) {
        if (fd_install_console(p)) panic("B48 install");
        if (!p->fds[0]->readable || p->fds[0]->writable ||
            !p->fds[1]->readable || !p->fds[1]->writable ||
            !p->fds[2]->writable) panic("B48 modes");
        if (b_console_io(p->fds[0], false, 0, 0) ||
            b_console_io(p->fds[1], true, 0, 0) ||
            b_console_io(p->fds[0], true, 0, 0) != -EBADF ||
            b_console_io(p->fds[1], true, 0, UINT64_MAX) != -EINVAL ||
            b_console_io(p->fds[0], false, 1, 1) != -EPERM ||
            b_console_io(p->fds[1], true, 1, 1) != -EPERM)
            panic("B48 console access");
        int duplicate = fd_dup(p, 1);
        if (duplicate != 3 || fd_close(p, 1) || fd_close(p, duplicate))
            panic("B48 dup");
        if (fd_close(p, 0) || fd_close(p, 2)) panic("B48 close");
    }
    if (fd_install_console(p)) panic("B48 inherit setup");
    struct proc *child = 0;
    if (proc_reserve_slot(&child) || fd_inherit(p, child)) panic("B48 inherit");
    fd_rollback(p);
    if (b_console_io(child->fds[1], true, 0, 0)) panic("B48 inherited console");
    fd_rollback(child);
    proc_release_slot(child);
    proc_release_slot(p);
    if (root->ref != refs || page_free_count() != pages)
        panic("B48 resource leak");
    trace_end();
    uart_puts("B48_CONSOLE: PASS\n");
    for (;;) __asm__ volatile("wfi");
}
