#include <uapi/errno.h>
#include <kernel/fs.h>
#include <kernel/buf.h>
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

/* 在进入文件系统事务之前单独验证同块竞争，避免把 fs_lock 当作槽锁。 */
static struct buf *shared_slot;
static volatile unsigned readers;
static struct file *reader, *writer, *shared;
static volatile unsigned finished;
static char transfer[513];

static void worker(struct proc *p) {
    struct buf *held;
    if (p == workers[0]) {
        CHECK(!buf_hold(256, &shared_slot));
        spin_assert_schedulable();
        proc_yield();
        CHECK(!readers && workers[1]->state == SLEEPING && workers[2]->state == SLEEPING);
        buf_drop(shared_slot);
        proc_yield();
        CHECK(readers == 2);
        uart_puts("CACHE: shared slot sleep and wake PASS\n");
    } else {
        CHECK(!buf_hold(256, &held));
        CHECK(held == shared_slot && held->bno == 256 && held->valid);
        ++readers;
        buf_drop(held);
        proc_yield();
    }
    if (p == workers[0]) {
        CHECK(fs_mkdir("/first") == 0);
        CHECK(!journal_active());
        progress |= 2;
        proc_yield();
        CHECK(progress == 15 && proc_ready_validate() == 0);
        CHECK(!journal_active());
        uart_puts("FS_LOCK: wakeup, lookup and second commit PASS\n");
        CHECK(!pipe_create(&reader, &writer));
        CHECK(!fs_open_flags(0, "/shared", O_CREATE | O_RDWR, &shared));
        file_get(shared);
        file_get(shared);
        transfer[512] = 'Z';
        proc_yield();
        CHECK(workers[1]->state == SLEEPING && !finished);
        CHECK(file_write(writer, transfer, sizeof transfer) == sizeof transfer);
        file_put(writer);
        while (finished != 2) proc_yield();
        CHECK(shared->offset == 2 && shared->ref == 1);
        char result[2];
        CHECK(fs_pread(shared, 0, result, 2) == 2);
        CHECK((result[0] == 'a' && result[1] == 'b') ||
              (result[0] == 'b' && result[1] == 'a'));
        file_put(shared);
        uart_puts("C5: pipe sleep wake and shared writes PASS\n");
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
    while (!shared) proc_yield();
    if (p == workers[1]) {
        char bytes[512];
        CHECK(file_read(reader, bytes, sizeof bytes) == 512);
        CHECK(file_read(reader, bytes, 1) == 1 && bytes[0] == 'Z');
        CHECK(!file_read(reader, bytes, 1));
        file_put(reader);
        CHECK(file_write(shared, "a", 1) == 1);
    } else {
        while (workers[1]->state != SLEEPING || !writer) proc_yield();
        proc_yield();
        CHECK(file_write(shared, "b", 1) == 1);
    }
    file_put(shared);
    ++finished;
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
