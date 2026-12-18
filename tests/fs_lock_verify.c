#include <uapi/errno.h>
#include <kernel/fs.h>
#include <kernel/journal.h>
#include <kernel/mm.h>
#include <kernel/panic.h>
#include <kernel/proc.h>
#include <kernel/uart.h>
#include "../kernel/proc_internal.h"

#define CHECK(x) do { if (!(x)) panic("文件系统锁验证失败：" #x); } while (0)
static struct proc *workers[3];
static volatile unsigned progress;

void fs_verify_before_commit(void) {
    if (proc_current() != workers[0] || progress) return;
    CHECK(journal_active());
    progress = 1;
    spin_assert_schedulable();
    proc_yield();
    CHECK(workers[1]->state == SLEEPING && workers[2]->state == SLEEPING);
    CHECK(journal_active() && progress == 1);
    uart_puts("FS_LOCK: reader and writer sleeping PASS\n");
}

static void worker(struct proc *p) {
    if (p == workers[0]) {
        CHECK(fs_mkdir("/first") == 0);
        CHECK(!journal_active());
        progress |= 2;
        proc_yield();
        CHECK(progress == 15 && proc_ready_validate() == 0);
        CHECK(!journal_active());
        uart_puts("FS_LOCK: wakeup, lookup and second commit PASS\n");
        register unsigned long eid __asm__("a7") = 8;
        __asm__ volatile("ecall" : : "r"(eid) : "memory");
        panic("关机失败");
    }
    CHECK(progress == 1);
    if (p == workers[1]) {
        char name[28];
        struct inode *dir = namei("/first", NULL, name);
        CHECK((progress & 2) && dir && fs_isdir(dir));
        inode_put(dir);
        progress |= 4;
    } else {
        CHECK(fs_mkdir("/first") == -EEXIST && !journal_active());
        uart_puts("FS_LOCK: abort released transaction PASS\n");
        CHECK(fs_mkdir("/second") == 0 && (progress & 2));
        progress |= 8;
    }
    spin_assert_schedulable();
    for (;;) proc_yield();
}

_Noreturn void fs_lock_verify(void) {
    for (unsigned i = 0; i < 3; i++) {
        struct aspace *as = NULL;
        CHECK(!proc_reserve_slot(&workers[i]));
        CHECK(!as_create(&as) && !proc_bind_aspace(workers[i], as));
        CHECK(!proc_prepare_first_run(workers[i], worker));
        CHECK(!proc_publish_runnable(workers[i]));
    }
    proc_scheduler_start();
}
