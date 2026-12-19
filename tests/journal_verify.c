#include <kernel/block.h>
#include <kernel/proc.h>
#include "../kernel/proc_internal.h"
#include <kernel/buf.h>
#include <kernel/fs.h>
#include <kernel/journal.h>
#include <kernel/panic.h>
#include <kernel/trace.h>
#include <kernel/uart.h>
#include <uapi/errno.h>

/* 仅在一次性 mkfs 镜像运行。末两扇区用作独立的后像标记。 */
#define TARGET (FS_TOTAL_BLOCKS - 2)
#define CHECK(x) do { if (!(x)) panic("日志验证失败：" #x); } while (0)
static uint8_t data[FS_BLOCK_SIZE];

/* 使用一次性干净镜像上的空闲块，覆盖原先优先驱逐的尾部槽。 */
static void verify_cache_pressure(void) {
    _Static_assert(NBUF == 64, "V1 缓存槽数");
    static struct buf *slots[NBUF];
    const unsigned start = 256;
    binit();
    for (unsigned i = 0; i < NBUF; i++) {
        slots[i] = bread(start + i);
        CHECK(slots[i] && slots[i]->data[0] == 0);
    }
    for (unsigned i = 0; i < NBUF; i++)
        CHECK(slots[i]->bno == start + i && bread(start + i) == slots[i]);

    struct buf *extra = slots[0];
    for (unsigned i = 0; i < NBUF; ++i)
        CHECK(!buf_hold(start + i, &slots[i]));
    CHECK(buf_hold(start + NBUF, &extra) == -ENOMEM && !extra);
    for (unsigned i = 0; i < NBUF; ++i)
        CHECK(slots[i]->bno == start + i && !slots[i]->data[0]);
    buf_drop(slots[0]);
    CHECK(!buf_hold(start + NBUF, &extra) && extra == slots[0]);
    buf_drop(extra);
    for (unsigned i = 1; i < NBUF; ++i) buf_drop(slots[i]);
    CHECK(buf_hold(FS_TOTAL_BLOCKS, &extra) == -EINVAL && !extra);
    CHECK(!trace_write_count());
    uart_puts("CACHE: held slots, ENOMEM and reuse PASS\n");

    CHECK(journal_begin(1) == 0);
    CHECK(journal_begin(2) == -EBUSY);
    CHECK(journal_replay() == -EBUSY);
    for (unsigned i = NBUF - FS_LOG_CAPACITY; i < NBUF; i++) {
        struct buf *b = slots[i];
        journal_touch(b);
        b->data[0] = (uint8_t)(i + 1);
        b->dirty = 1;
        CHECK(!bwrite(b) && journal_pinned(b));
    }
    CHECK(journal_log(start + NBUF, data) == -ELOGFULL);
    for (unsigned i = NBUF; i < 3 * NBUF; i++)
        CHECK(bread(start + i));
    for (unsigned i = NBUF - FS_LOG_CAPACITY; i < NBUF; i++) {
        CHECK(bread(start + i) == slots[i] && slots[i]->data[0] == i + 1);
        CHECK(!block_read(start + i, data) && data[0] == 0);
    }
    journal_abort(-ELOGFULL);
    for (unsigned i = NBUF - FS_LOG_CAPACITY; i < NBUF; i++) {
        CHECK(!journal_pinned(slots[i]) && !slots[i]->dirty);
        CHECK(slots[i]->data[0] == 0 && bread(start + i) == slots[i]);
    }
    CHECK(!trace_write_count());
    uart_puts("CACHE: 64 slots, 16 pins, 128 misses, abort PASS\n");
}

static _Noreturn void stop(void) {
    uint64_t writes = trace_write_count();
    CHECK(block_successful_write_count() == writes);
    trace_end();
    CHECK(block_successful_write_count() == writes);
    register unsigned long eid __asm__("a7") = 8;
    __asm__ volatile("ecall" : : "r"(eid) : "memory");
    panic("关机失败");
}

/* 通过当前进程构造和回滚入口验证引用转交，保留原公共 ABI。 */
static void verify_cwd(int mounted) {
    struct proc *p = NULL;
    CHECK(!proc_reserve_slot(&p));
    if (mounted) {
        struct inode *root = fs_root();
        CHECK(root && root->ref == 1);
        CHECK(!proc_init_cwd(p) && p->cwd == root && root->ref == 2);
        CHECK(proc_init_cwd(p) == -EINVAL && root->ref == 2);
        proc_drop_c_resources(p);
        CHECK(!p->cwd && root->ref == 1);
    } else {
        CHECK(proc_init_cwd(p) == -EIO && !p->cwd);
    }
    proc_release_slot(p);
    uart_puts("CWD: ownership PASS\n");
}

#ifdef FS_OP_VERIFY
/* 仅提供测试操作身份，不模拟 B 的系统调用。 */
static uint64_t op_id;
uint64_t fs_verify_op_id(void) { return op_id; }

static _Noreturn void verify_file(void) {
    static uint8_t content[2500];
    char path[] = "/journal-test";
    struct file *f = fs_open(path, 0);
    if (f && !block_alloc_peek()) {
        /* 仅供宿主构造的全满位图镜像，文件前五块已存在。 */
        CHECK(f->ip->disk_inode.size == 5 * BSIZE);
        fs_close(f);
        f = fs_open(path, 1);
        CHECK(f);
        f->offset = 5 * BSIZE;
        op_id = 103;
        CHECK(fs_fwrite(f, content, 1) == -ENOSPC);
        CHECK(f->offset == 5 * BSIZE && f->ip->disk_inode.size == 5 * BSIZE);
        CHECK(!f->ip->disk_inode.direct[5] && !journal_active());
        fs_close(f);
        op_id = 104;
        CHECK(fs_mkdir("/no-space") == -ENOSPC);
        CHECK(!journal_active() && !fs_open("/no-space", 0));
        CHECK(!trace_write_count());
        uart_puts("FILE: full bitmap rollback PASS\n");
        stop();
    }
    if (f) {
        CHECK(fs_fread(f, content, sizeof content) == (int)sizeof content);
        for (unsigned i = 0; i < sizeof content; i++)
            CHECK(content[i] == (uint8_t)(i * 37 + 11));
        CHECK(fs_fread(f, content, 1) == 0);
        fs_close(f);
        CHECK(!trace_write_count());
        uart_puts("FILE: reboot read and close without writes PASS\n");
        stop();
    }
    op_id = 101;
    trace_op_begin(op_id, "create", path, 0);
    f = fs_open_create(path, 1);
    CHECK(f);
    trace_op_end(op_id, 0);
    for (unsigned i = 0; i < sizeof content; i++)
        content[i] = (uint8_t)(i * 37 + 11);
    op_id = 102;
    trace_op_begin(op_id, "write", path, sizeof content);
    int bytes = fs_fwrite(f, content, sizeof content);
    CHECK(bytes == (int)sizeof content && f->offset == sizeof content);
    trace_op_end(op_id, bytes);
    uint64_t count = trace_write_count();
    fs_close(f);
    CHECK(trace_write_count() == count);
    uart_puts("FILE: create and split write PASS\n");
    stop();
}
#endif

_Noreturn void journal_verify(void) {
    trace_begin_host("local-c3", 1);
    CHECK(block_read(FS_LOG_COMMIT_BLK, data) == 0);
    int pending = data[0] != 0;
    struct buf *old = bread(TARGET);
    CHECK(old);
    int clean_restart = !pending && old->data[0] == 41;
    CHECK(old->data[0] == 41 || old->data[0] == 0);
    int rc = fs_init();
    verify_cwd(rc == 0);
    if (!rc) {
        struct fsstat_v1 sample;
        fs_stats(&sample);
        CHECK(sample.version == 1 && sample.size == sizeof sample);
        CHECK(sample.raw_block_writes == trace_write_count());
        CHECK(sample.raw_block_writes == block_successful_write_count());
        uart_puts("C9: mount write counter PASS\n");
    }
#ifdef FS_OP_VERIFY
    CHECK(!rc);
    verify_file();
#endif
    if (rc == -ECORRUPT && pending) {
        CHECK(!fs_root());
        uart_puts("J5: 拒绝坏日志 PASS\n");
        stop();
    }
    CHECK(rc == 0);
    struct inode *root = fs_root();
    CHECK(root && root->ref == 1);
    inode_get(root);
    CHECK(root->ref == 2 && fs_root() == root);
    inode_put(root);
    CHECK(root->ref == 1);
    if (clean_restart) {
        CHECK(journal_begin(1) == 0);
        journal_abort(-EINVAL);
        uart_puts("干净重启编号 PASS\n");
        stop();
    }
    if (pending) {
        /* 根 inode 加载可复用该槽；只有旧目标仍然命中才算未失效。 */
        CHECK(!old->valid || old->bno != TARGET);
        for (unsigned i = 0; i < 2; i++) {
            struct buf *b = bread(TARGET + i);
            CHECK(b && b->data[0] == 41 + i);
        }
        int next = journal_begin(1);
        if (next == -EOVERFLOW) {
            CHECK(!journal_active() && journal_begin(2) == -EOVERFLOW);
            uart_puts("恢复最大编号拒绝回绕 PASS\n");
            stop();
        }
        CHECK(next == 0);
        journal_abort(-EINVAL);
        uart_puts("J4: 恢复及旧缓存失效 PASS\n");
        stop();
    }
    verify_cache_pressure();
    for (unsigned i = 0; i < 2; i++) {
        CHECK(journal_begin(i + 2) == 0);
        data[0] = 11 + i;
        CHECK(journal_log(TARGET - 1, data) == 0);
        CHECK(journal_commit() == 0);
    }
    struct fsstat_v1 live;
    fs_stats(&live);
    CHECK(live.raw_block_writes && live.raw_block_writes == trace_write_count());
    CHECK(live.raw_block_writes == block_successful_write_count());
    CHECK(journal_begin(4) == 0);
    for (unsigned i = 0; i < 2; i++) {
        data[0] = 41 + i;
        CHECK(journal_log(TARGET + i, data) == 0);
    }
    CHECK(journal_commit_crash() == 0);
    CHECK(block_read(TARGET, data) == 0 && !data[0]);
    uart_puts("J4: 已提交未安装 PASS\n");
    stop();
}
