#include <kernel/block.h>
#include <kernel/fs.h>
#include <kernel/buf.h>
#include <kernel/mm.h>
#include <kernel/panic.h>
#include <kernel/uart.h>
#include <uapi/errno.h>

#define CHECK(x) do { if (!(x)) panic("文件验证失败 " #x); } while (0)
extern const unsigned char init_elf_start[], init_elf_end[];
static struct file *slots[128];
static unsigned char data[FS_MAX_BYTES];

/* 仅在测试中临时破坏缓存中的索引末项，退出前恢复原值。 */
static void reclaim_check(struct inode *cwd, struct file *f) {
    struct inode *ip = f->ip;
    inode_get(ip);
    file_put(f);
    struct fsstat_v1 begin, end;
    fs_stats(&begin);
    uint32_t index = ip->disk_inode.indirect;
    uint32_t bad[] = {FS_BITMAP_START, FS_TOTAL_BLOCKS, index,
                      ip->disk_inode.direct[0], block_alloc_peek()};
    for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        struct buf *b;
        CHECK(!buf_hold(index, &b));
        uint32_t saved = ((uint32_t *)b->data)[127];
        ((uint32_t *)b->data)[127] = bad[i];
        buf_drop(b);
        struct file *g;
        CHECK(fs_open_flags(cwd, "limit", O_TRUNC | O_RDWR, &g) == -ECORRUPT && !g);
        CHECK(fs_unlink_at(cwd, "limit") == -ECORRUPT);
        CHECK(!buf_hold(index, &b));
        ((uint32_t *)b->data)[127] = saved;
        buf_drop(b);
        CHECK(ip->disk_inode.size == FS_MAX_BYTES && fs_bitmap_test(saved) == 1);
    }
    inode_put(ip);
    fs_stats(&end);
    CHECK(begin.raw_block_writes == end.raw_block_writes && begin.free_data_blocks == end.free_data_blocks);
    CHECK(!fs_open_flags(cwd, "limit", O_RDONLY, &f));
    CHECK(file_read(f, data, sizeof data) == FS_MAX_BYTES);
    for (unsigned i = 0; i < sizeof data; ++i) CHECK(data[i] == (unsigned char)(i * 17 + i / 512));
    file_put(f);
    uart_puts("C8: reclaim validation PASS\n");
}

static void metadata_check(void) {
    struct fsstat_v1 before, after;
    struct file *f, *g;
    fs_stats(&before);
    buf_read_fail_block = FS_DATA_START;
    CHECK(fs_open_flags(0, "/bin", O_CREATE | O_RDWR, &g) == -EIO && !g);
    buf_read_fail_block = 0;
    buf_bwrite_force_fail = 1;
    CHECK(fs_open_flags(0, "/fault", O_CREATE | O_RDWR, &g) == -EIO && !g);
    buf_bwrite_force_fail = 0;
    CHECK(fs_open_flags(0, "/fault", O_RDONLY, &g) == -ENOENT && !g);
    CHECK(!fs_open_flags(0, "/fault", O_CREATE | O_RDWR, &f));
    struct fsstat_v1 start;
    fs_stats(&start);
    buf_read_fail_block = FS_BITMAP_START;
    CHECK(file_write(f, "abc", 3) == -EIO);
    fs_stats(&after);
    for (unsigned i = 0; i < sizeof after; ++i)
        CHECK(((const unsigned char *)&after)[i] == 0);
    uart_puts("C9: zero snapshot PASS\n");
    buf_read_fail_block = FS_INODE_START + f->ip->ino / 8;
    CHECK(file_write(f, "abc", 3) == -EIO);
    CHECK(!f->offset && !f->ip->disk_inode.size && !f->ip->disk_inode.direct[0]);
    buf_read_fail_block = 0;
    fs_stats(&after);
    CHECK(after.free_data_blocks == start.free_data_blocks);
    CHECK(after.raw_block_writes == start.raw_block_writes);
    CHECK(after.committed_txns == start.committed_txns);
    CHECK(after.aborted_txns == start.aborted_txns + 2);
    CHECK(file_write(f, "abc", 3) == 3);
    buf_read_fail_block = FS_INODE_START + f->ip->ino / 8;
    CHECK(fs_open_flags(0, "/fault", O_RDWR | O_TRUNC, &g) == -EIO && !g);
    buf_read_fail_block = 0;
    CHECK(f->offset == 3 && f->ip->disk_inode.size == 3);
    file_put(f);
    buf_read_fail_block = FS_BITMAP_START;
    CHECK(fs_unlink("/fault") == -EIO);
    buf_read_fail_block = 0;
    CHECK(!fs_open_flags(0, "/fault", O_RDONLY, &f));
    CHECK(file_read(f, data, 3) == 3 && data[0] == 'a' && data[1] == 'b' && data[2] == 'c');
    file_put(f);
    CHECK(!fs_unlink("/fault"));
    fs_stats(&after);
    CHECK(before.free_data_blocks == after.free_data_blocks && before.free_inodes == after.free_inodes);
    uart_puts("C7: metadata rollback PASS\n");
}


static void pipe_check(void) {
    uint64_t pages = page_free_count();
    struct file *r, *w;
    CHECK(!pipe_create(&r, &w));
    CHECK(file_read(w, data, 1) == -EBADF && file_write(r, data, 1) == -EBADF);
    CHECK(file_getdents(r, 0, 0) == -ENOTDIR);
    file_get(w);
    file_put(w);
    CHECK(file_write(w, "abc", 3) == 3);
    file_put(w);
    CHECK(file_read(r, data, 4) == 3 && data[0] == 'a' && data[2] == 'c');
    CHECK(!file_read(r, data, 1));
    file_put(r);
    CHECK(!pipe_create(&r, &w));
    file_put(r);
    CHECK(file_write(w, data, 1) == -EPIPE);
    file_put(w);
    for (int i = 0; i < 127; ++i) CHECK((slots[i] = file_alloc()));
    CHECK(pipe_create(&r, &w) == -ENFILE && !r && !w);
    CHECK((slots[127] = file_alloc()));
    CHECK(fs_open_flags(0, "/missing", O_CREATE | O_RDWR, &r) == -ENFILE && !r);
    for (int i = 0; i < 128; ++i) file_put(slots[i]);
    CHECK(!fs_open("/missing", 0) && pages == page_free_count());
    uart_puts("C5: pipe EOF EPIPE partial allocation rollback PASS\n");
}

_Noreturn void c_files_verify(void) {
    /* 在一次性镜像原样写回末块，证明日志外的成功请求也会计入。 */
    struct fsstat_v1 sample;
    fs_stats(&sample);
    CHECK(sample.version == 1 && sample.size == sizeof sample && !sample.raw_block_writes);
    CHECK(!block_read(FS_TOTAL_BLOCKS - 1, data));
    CHECK(!storage_fence());
    CHECK(block_write(FS_TOTAL_BLOCKS - 1, 0) < 0);
    CHECK(!block_successful_write_count());
    CHECK(!block_write(FS_TOTAL_BLOCKS - 1, data));
    fs_stats(&sample);
    CHECK(sample.raw_block_writes == 1 && !sample.committed_txns);
    CHECK(block_successful_write_count() == 1);
    uart_puts("C9: direct write counter PASS\n");
    pipe_check();
    size_t len = init_elf_end - init_elf_start;
    CHECK(len > 4096 && len < FS_MAX_BYTES && init_elf_start[0] == 127);
    struct inode *cwd, *exe;
    struct file *f, *g;
    struct fsstat_v1 before, after;
    fs_stats(&before);
    int rc = fs_lookup_dir(0, "/bin", &cwd);
    if (rc == -ENOENT) {
        CHECK(!fs_mkdir("/bin") && !fs_lookup_dir(0, "/bin", &cwd));
        CHECK(!fs_open_at(cwd, "app", FS_FILE_WRITE | O_CREATE, &f));
        CHECK(file_read(f, data, 1) == -EBADF);
        CHECK(file_write(f, init_elf_start, len) == (ssize_t)len);
        CHECK(f->ip->disk_inode.indirect);
        file_put(f);
        CHECK(!fs_open_flags(cwd, "limit", O_RDWR | O_CREATE, &f));
        for (unsigned i = 0; i < sizeof data; ++i) data[i] = (unsigned char)(i * 17 + i / 512);
        CHECK(file_write(f, data, sizeof data) == FS_MAX_BYTES);
        CHECK(file_write(f, data, 1) == -EFBIG && f->offset == FS_MAX_BYTES);
        file_put(f);
        fs_stats(&after);
        CHECK(after.raw_block_writes == block_successful_write_count());
        CHECK(after.logical_bytes_written == len + FS_MAX_BYTES);
        CHECK(after.committed_txns && after.raw_block_writes > after.committed_txns);
        CHECK(before.free_inodes == after.free_inodes + 3);
        uart_puts("C5: ELF and 69632 bytes persisted PASS\n");
    } else {
        CHECK(!before.logical_bytes_written);
        struct file *legacy = fs_open("/bin/app", 0);
        CHECK(legacy);
        for (size_t pos = 0; pos < len; ) {
            int n = fs_pread(legacy, pos, data + pos, 4096);
            CHECK(n > 0 && (size_t)n <= len - pos);
            pos += n;
        }
        CHECK(!legacy->offset && !fs_pread(legacy, len, data, 1));
        for (size_t i = 0; i < len; ++i) CHECK(data[i] == init_elf_start[i]);
        fs_close(legacy);
        CHECK(!rc && !fs_exec_open(cwd, "./app", &exe));
        CHECK(!fs_open_at(cwd, "app", FS_FILE_READ, &f));
        CHECK(file_write(f, data, 1) == -EBADF);
        CHECK(fs_open_flags(cwd, "app", O_TRUNC | O_RDWR, &g) == -EBUSY && !g);
        CHECK(fs_unlink("/bin/app") == -EBUSY);
        CHECK(fs_unlink_at(cwd, "app") == -EBUSY);
        buf_read_fail_block = exe->disk_inode.indirect;
        CHECK(fs_exec_pread(exe, data, 1, 4096) == -EIO);
        buf_read_fail_block = 0;
        CHECK(fs_exec_pread(exe, data, sizeof data, 0) == (ssize_t)len);
        for (size_t i = 0; i < len; ++i) CHECK(data[i] == init_elf_start[i]);
        CHECK(!fs_exec_pread(exe, data, 1, len));
        fs_exec_close(exe);
        CHECK(fs_pread(f, 4090, data, 32) == 32 && !f->offset);
        for (unsigned i = 0; i < 32; ++i) CHECK(data[i] == init_elf_start[4090+i]);
        file_get(f);
        CHECK(file_read(f, data, 2) == 2);
        file_put(f);
        CHECK(file_read(f, data, 1) == 1 && data[0] == 'L');
        CHECK(!fs_open_at(cwd, "app", FS_FILE_READ, &g) && !g->offset);
        file_put(g);
        file_put(f);
        uart_puts("C5: reboot ELF byte compare and shared offset PASS\n");
        CHECK(!fs_open_flags(cwd, ".", O_RDONLY, &f));
        struct dirent_v1 entries[4];
        CHECK(file_read(f, data, 1) == -EISDIR);
        CHECK(!file_getdents(f, 0, 0) && !f->offset);
        CHECK(file_getdents(f, entries, 2) == 2 && entries[0].type == FILE_TYPE_DIR);
        file_get(f);
        CHECK(file_getdents(f, entries, 4) == 2 && entries[0].name[0] == 'a');
        CHECK(entries[0].type == FILE_TYPE_REG && !entries[0].reserved);
        file_put(f);
        CHECK(file_getdents(f, entries, 4) == 0);
        file_put(f);
        CHECK(fs_open_flags(cwd, ".", O_RDWR, &f) == -EISDIR);
        CHECK(fs_open_flags(cwd, "app/x", 0, &f) == -ENOTDIR);
        for (unsigned i = 0; i < 128; ++i) CHECK((slots[i] = file_alloc()));
        CHECK(fs_open_flags(cwd, "limit", O_TRUNC | O_RDWR, &f) == -ENFILE && !f);
        for (unsigned i = 0; i < 128; ++i) file_put(slots[i]);
        CHECK(!fs_open_flags(cwd, "limit", O_RDONLY, &f));
        CHECK(file_read(f, data, sizeof data) == FS_MAX_BYTES);
        for (unsigned i = 0; i < sizeof data; ++i) CHECK(data[i] == (unsigned char)(i * 17 + i / 512));
        uint32_t index = f->ip->disk_inode.indirect;
        reclaim_check(cwd, f);
        CHECK(!fs_open_flags(cwd, "limit", O_RDWR | O_TRUNC, &f));
        struct stat_v1 st;
        CHECK(!file_stat(f, &st) && !st.size && !fs_bitmap_test(index));
        file_put(f);
        CHECK(!fs_exec_open(cwd, "app", &exe));
        CHECK(fs_unlink_at(cwd, "app") == -EBUSY);
        fs_exec_close(exe);
        char name[28];
        struct inode *tmp = namei_at(cwd, "app", 0, name);
        CHECK(tmp && !file_new_inode(tmp, O_RDONLY, &g));
        CHECK(fs_unlink_at(cwd, "app") == -EBUSY);
        file_put(g);
        CHECK(!fs_unlink_at(cwd, "app"));
        CHECK(file_new_inode(tmp, O_RDONLY, &g) == -ENOENT && !g);
        inode_put(tmp);
        CHECK(!fs_unlink_at(cwd, "limit"));
        fs_stats(&after);
        CHECK(after.free_inodes == before.free_inodes + 2);
        CHECK(after.free_data_blocks == before.free_data_blocks + 138 + (len + 511) / 512);
        CHECK(!fs_mkdir_at(cwd, "sub"));
        CHECK(fs_unlink_at(cwd, "sub") == -EISDIR);
        CHECK(!fs_unlink("/bin/sub"));
        metadata_check();
        uart_puts("C5: chunked ELF and stats PASS\n");
        uart_puts("C5: directory pagination truncate and reclaim PASS\n");
    }
    inode_put(cwd);
    register unsigned long eid __asm__("a7") = 8;
    __asm__ volatile("ecall" : : "r"(eid) : "memory");
    panic("关机失败");
}
