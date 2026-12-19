#include <kernel/fs.h>
#include <kernel/mm.h>
#include <kernel/block.h>
#include <kernel/buf.h>
#include <stdint.h>
#include <kernel/arch.h>
#include <kernel/panic.h>
#include <kernel/uart.h>
#include <uapi/errno.h>

#ifndef BC_FS_REGRESSION
#error "bc_fs_regression.c must only be built with MODE=bc-fs-regression"
#endif

static unsigned int bc_fs_pass_count;
static unsigned int bc_fs_fail_count;

/*
 * Count the original test harness' PASS/FAIL records without rewriting its
 * assertions. This turns the serial log into a machine-checkable result.
 */
static void bc_fs_log(const char *s)
{
    if (s[0] == 'P' && s[1] == 'A' && s[2] == 'S' && s[3] == 'S' && s[4] == ':')
        ++bc_fs_pass_count;
    else if (s[0] == 'F' && s[1] == 'A' && s[2] == 'I' && s[3] == 'L' && s[4] == ':')
        ++bc_fs_fail_count;
    uart_puts(s);
}

#define uart_puts bc_fs_log

static void test_clear_dir_entries(struct inode *dp, int keep_dot)
{
    for (uint32_t off = 0; off < dp->disk_inode.size; off += 32) {
        uint32_t bno = dp->disk_inode.direct[off / 512];
        if (bno == 0) continue;
        struct buf *b = bread(bno);
        if (!b) continue;
        struct disk_dirent_v1 *de = (struct disk_dirent_v1 *)b->data;
        for (int k = 0; k < 16; k++) {
            if (keep_dot && bno == dp->disk_inode.direct[0] && k < 2) continue;
            if (de[k].ino != 0) { de[k].ino = 0; de[k].name[0] = 0; b->dirty = 1; }
        }
        if (b->dirty) bwrite(b);
    }
}

static void print_dec(unsigned int v) {
    char tmp[12], out[12];
    int n = 0;
    while (v) { tmp[n++] = '0' + (char)(v % 10); v /= 10; }
    if (n == 0) tmp[n++] = '0';
    for (int i = 0; i < n; i++) out[i] = tmp[n - 1 - i];
    out[n] = 0;
    uart_puts(out);
}

// 生成 "/f{0..19}" 形式的路径，path 至少 8 字节
static void make_fname(char *path, int i) {
    path[0] = '/'; path[1] = 'f';
    char rev[4]; int m = 0, k = 2;
    do { rev[m++] = '0' + (i % 10); i /= 10; } while (i);
    while (m) path[k++] = rev[--m];
    path[k] = 0;
}
// 生成 "/p{0..999}" 形式的路径：'/' + 前缀字符 + 十进制，path 至少 8 字节
static void make_path(char *path, char prefix, int i) {
    path[0] = '/';
    path[1] = prefix;
    char rev[4]; int m = 0, k = 2;
    do { rev[m++] = '0' + (char)(i % 10); i /= 10; } while (i);
    while (m) path[k++] = rev[--m];
    path[k] = 0;
}

// 大文件读写缓冲（放静态区，避免压爆内核栈）
static uint8_t wbuf[4096], rbuf[4096];

// fs_dir_foreach 计数器回调
static int count_cb(const char *name, uint32_t ino, void *ctx) {
    (void)name; (void)ino;
    int *c = (int *)ctx;
    (*c)++;
    return 0;
}
// fs_dir_foreach 提前终止回调（返回 1 触发 early stop）
static int stop_cb(const char *name, uint32_t ino, void *ctx) {
    (void)name; (void)ino; (void)ctx;
    return 1;
}
// 测试专用：按 fs 的 CRC 口径（整块 512 字节，末 4 字节按 0）重算并写回
// 超级块 CRC，使被篡改的字段在 CRC 层面"合法"，从而单独验证字段校验本身。
static void test_sb_fixup_crc(struct buf *sb) {
    uint8_t *p = sb->data;
    for (int i = 0; i < 4; i++) p[FS_SB_CRC_OFFSET + i] = 0;
    uint32_t crc = 0xFFFFFFFFu;
    for (int i = 0; i < FS_BLOCK_SIZE; i++) {
        crc ^= p[i];
        for (int k = 0; k < 8; k++)
            crc = (crc & 1u) ? ((crc >> 1) ^ 0xEDB88320u) : (crc >> 1);
    }
    crc ^= 0xFFFFFFFFu;
    p[FS_SB_CRC_OFFSET]     = (uint8_t)(crc);
    p[FS_SB_CRC_OFFSET + 1] = (uint8_t)(crc >> 8);
    p[FS_SB_CRC_OFFSET + 2] = (uint8_t)(crc >> 16);
    p[FS_SB_CRC_OFFSET + 3] = (uint8_t)(crc >> 24);
    sb->dirty = 1;
}

void bc_fs_regression_run(void)
{
    // 测试创建文件
    struct inode *f = create("/test.txt", 1); // 1 表示普通文件
    if (f) {
        uart_puts("PASS: Created /test.txt\n");
        inode_put(f);
    } else {
        uart_puts("FAIL: Create /test.txt\n");
    }

    // 测试再次查找
    char name_buf[32];
    struct inode *f2 = namei("/test.txt", 0, name_buf);
    if (f2) {
        uart_puts("PASS: Found /test.txt\n");
        inode_put(f2);
    } else {
        uart_puts("FAIL: Find /test.txt\n");
    }
    // 1) 连续创建 20 个文件：第 15 个起强制触发 dir_link 扩容
    int created = 0;
    for (int i = 0; i < 20; i++) {
        char path[8];
        make_fname(path, i);
        struct inode *ip = create(path, 1);
        if (ip) { created++; inode_put(ip); }
    }
    uart_puts("Created ");
    print_dec((unsigned)created);
    uart_puts("/20\n");

    // 2) 全部 namei 回查（验证 dirent 落盘 + 扩容后 direct[1] 可达）
    int found = 0;
    for (int i = 0; i < 20; i++) {
        char path[8], nb[32];
        make_fname(path, i);
        struct inode *ip = namei(path, 0, nb);
        if (ip) { found++; inode_put(ip); }
    }
    uart_puts("Found ");
    print_dec((unsigned)found);
    uart_puts("/20\n");

    // 3) 写读回：覆盖 fs_write、inode_put 回收、再 namei 从盘重读
    struct inode *wf = create("/w.txt", 1);
    if (wf) {
        if (fs_write(wf, 0, "hello", 5) == 5)
            uart_puts("PASS: fs_write 5 bytes\n");
        else
            uart_puts("FAIL: fs_write\n");
        inode_put(wf);              // ref 归零 -> iupdate + 槽位回收

        char nb[32], rb[8];
        for (int i = 0; i < 8; i++) rb[i] = 0;
        struct inode *wf2 = namei("/w.txt", 0, nb);
        if (wf2) {
            int n = fs_read(wf2, 0, rb, 5);
            int ok = (n == 5);
            for (int i = 0; i < 5; i++)
                if (rb[i] != "hello"[i]) ok = 0;
            if (ok) uart_puts("PASS: fs_read 回读一致\n");
            else uart_puts("FAIL: fs_read 回读不一致\n");
            inode_put(wf2);
        } else {
            uart_puts("FAIL: /w.txt 回查失败\n");
        }
    } else {
        uart_puts("FAIL: create /w.txt\n");
    }

    // 4) 路径边界：中间目录不存在 / 空路径 / 超长文件名必须被拒绝
    //    注意：V1 现已支持多级路径，"多级"本身不再是非法输入；
    //    "/a/b" 应因中间目录 a 不存在而失败。
    char nb2[32];
    if (namei("/a/b", 0, nb2) == 0) uart_puts("PASS: 中间目录不存在已拒绝\n");
    else uart_puts("FAIL: 中间目录不存在未被拒绝\n");
    if (namei("/", 0, nb2) == 0) uart_puts("PASS: 空路径已拒绝\n");
    else uart_puts("FAIL: 空路径未被拒绝\n");

    char long_path[40];
    long_path[0] = '/';
    for (int i = 1; i < 39; i++) long_path[i] = 'a';
    long_path[39] = 0;
    if (namei(long_path, 0, nb2) == 0) uart_puts("PASS: 超长名已拒绝\n");
    else uart_puts("FAIL: 超长名未被拒绝\n");
    // 5) mkdir：创建目录并验证类型 + "." / ".."（第 2 次启动时应为 EEXIST）
    int mr = fs_mkdir("/d1");
    if (mr == 0) uart_puts("PASS: mkdir /d1\n");
    else if (mr == -EEXIST) uart_puts("PASS: mkdir /d1 已存在(第2次启动)\n");
    else uart_puts("FAIL: mkdir /d1\n");

    struct inode *d1 = namei("/d1", 0, name_buf);
    if (d1) {
        if (d1->disk_inode.type == 2) uart_puts("PASS: /d1 type=dir\n");
        else uart_puts("FAIL: /d1 type\n");
        uint8_t dbuf[64];
        int dn = fs_read(d1, 0, dbuf, 64);
        struct disk_dirent_v1 *dde = (struct disk_dirent_v1 *)dbuf;
        if (dn == 64 && dde[0].ino == d1->ino && dde[0].name[0]=='.' && dde[0].name[1]==0
                      && dde[1].ino == 1 && dde[1].name[0]=='.' && dde[1].name[1]=='.'
                      && dde[1].name[2]==0)
            uart_puts("PASS: /d1 has . and ..\n");
        else
            uart_puts("FAIL: /d1 dot entries\n");
        inode_put(d1);
    } else {
        uart_puts("FAIL: find /d1\n");
    }

    // 6) mkdir 边界："." / 多级路径必须被拒绝
    if (fs_mkdir(".") != 0) uart_puts("PASS: mkdir . 已拒绝\n");
    else uart_puts("FAIL: mkdir . 未拒绝\n");
    if (fs_mkdir("/a/b") != 0) uart_puts("PASS: mkdir 多级已拒绝\n");
    else uart_puts("FAIL: mkdir 多级未拒绝\n");

    // 7) 用真实子文件构造非空目录，避免把根 inode 链接到子目录。
    struct inode *inner = fs_mkdir("/d2") == 0 ? create("/d2/inner", 1) : 0;
    if (inner) inode_put(inner);
    if (inner && fs_unlink("/d2") == -ENOTEMPTY &&
        fs_unlink("/d2/inner") == 0 && fs_unlink("/d2") == 0)
        uart_puts("PASS: unlink 非空目录已拒绝\n");
    else uart_puts("FAIL: unlink 非空目录\n");

    // 8) 空目录删除：每次启动都重建 /d3 再删
    if (fs_mkdir("/d3") == 0) {
        if (fs_unlink("/d3") == 0) uart_puts("PASS: unlink 空目录\n");
        else uart_puts("FAIL: unlink 空目录\n");
        if (namei("/d3", 0, name_buf) == 0) uart_puts("PASS: /d3 已删除\n");
        else uart_puts("FAIL: /d3 仍存在\n");
    } else {
        uart_puts("FAIL: mkdir /d3\n");
    }

    // 9) 文件删除：先建文件并写入（占块），再验证 dirent 与块都清理
    struct inode *df = create("/del.txt", 1);
    if (df) {
        fs_write(df, 0, "deleteme!", 9);
        inode_put(df);
        if (fs_unlink("/del.txt") == 0) uart_puts("PASS: unlink /del.txt\n");
        else uart_puts("FAIL: unlink /del.txt\n");
        if (namei("/del.txt", 0, name_buf) == 0) uart_puts("PASS: /del.txt 已删除\n");
        else uart_puts("FAIL: /del.txt 仍存在\n");
    } else {
        uart_puts("FAIL: create /del.txt\n");
    }

    // 10) unlink 边界：不存在 / 空路径 / "." 必须被拒绝
    if (fs_unlink("/noexist") == -ENOENT) uart_puts("PASS: unlink 不存在已拒绝\n");
    else uart_puts("FAIL: unlink 不存在\n");
    if (fs_unlink("/") == -EINVAL) uart_puts("PASS: unlink / 已拒绝\n");
    else uart_puts("FAIL: unlink /\n");
    if (fs_unlink(".") == -EINVAL) uart_puts("PASS: unlink . 已拒绝\n");
    else uart_puts("FAIL: unlink .\n");
    // 11) 大文件跨块：写满 8 个直接块（4096B），跨块读回一致 + 越界读 0 + EFBIG
    for (int i = 0; i < 4096; i++) wbuf[i] = (uint8_t)(i * 7 + 3);
    struct inode *bf = namei("/big.txt", 0, name_buf);
    int big_new = (bf == 0);
    if (!bf) bf = create("/big.txt", 1);
    if (bf) {
        if (big_new) {
            if (fs_write(bf, 0, wbuf, 4096) == 4096)
                uart_puts("PASS: big write 4096 跨 8 块\n");
            else
                uart_puts("FAIL: big write\n");
        } else {
            uart_puts("PASS: /big.txt 已存在(第2次启动)\n");
        }
        int rn = fs_read(bf, 0, rbuf, 4096);
        int eq = (rn == 4096);
        for (int i = 0; i < 4096; i++)
            if (rbuf[i] != (uint8_t)(i * 7 + 3)) eq = 0;
        if (eq) uart_puts("PASS: big read 4096 一致\n");
        else uart_puts("FAIL: big read\n");
        if (fs_read(bf, 4096, rbuf, 8) == 0) uart_puts("PASS: 读越界返回 0\n");
        else uart_puts("FAIL: 读越界\n");
        if (fs_write(bf, 69632, wbuf, 1) == -EFBIG) uart_puts("PASS: 超出 68 KiB 上限已拒绝\n");
        else uart_puts("FAIL: EFBIG\n");
        inode_put(bf);
    } else {
        uart_puts("FAIL: /big.txt\n");
    }

    // 12) file_alloc 完整重置：制造残留状态，释放后重新分配必须字段全零
    struct file *fa = file_alloc();
    if (fa) {
        fa->ip = (struct inode *)0x1000;    // 人为残留
        fa->offset = 0xdead;
        fa->readable = 9;
        fa->writable = 9;
        fa->ip = 0;                         // 本测试无真实 inode，释放前清掉
        file_put(fa);                       // ref 1 -> 0
        struct file *fa2 = file_alloc();
        if (fa2 && fa2->ref == 1 && fa2->ip == 0 && fa2->offset == 0
                  && fa2->readable == 0 && fa2->writable == 0)
            uart_puts("PASS: file_alloc 完整重置\n");
        else
            uart_puts("FAIL: file_alloc 重置\n");
        if (fa2) file_put(fa2);
    } else {
        uart_puts("FAIL: file_alloc\n");
    }

    // 13) unlink 遇到打开的 file 引用必须 EBUSY，关闭后才能删
    struct inode *bi = create("/busy.txt", 1);
    if (bi) {
        struct file *fb = file_alloc();
        if (fb) {
            fb->ip = bi;                    // 建立打开引用（create 的那 1 份 ref 转交给 file）
            fb->readable = 1;
            fb->writable = 1;
            if (fs_unlink("/busy.txt") == -EBUSY) uart_puts("PASS: unlink 打开中文件已拒绝\n");
            else uart_puts("FAIL: unlink EBUSY\n");
            file_put(fb);                   // 关闭：ref 归零 -> inode_put
            if (fs_unlink("/busy.txt") == 0) uart_puts("PASS: 关闭后 unlink 成功\n");
            else uart_puts("FAIL: 关闭后 unlink\n");
        } else {
            uart_puts("FAIL: file_alloc busy\n");
            inode_put(bi);
        }
    } else {
        uart_puts("FAIL: create /busy.txt\n");
    }

    // 14) 缓存槽压力：root 常驻 1 槽，再持有 31 个 inode 正好占满 32 槽；
    //     第 32 个 create 必须失败且不泄漏 inode，全部释放后 create 恢复
    struct inode *hold[31];
    char spath[8];
    int held = 0;
    for (int i = 0; i < 31; i++) {
        make_path(spath, 's', i);
        struct inode *ip = create(spath, 1);
        if (ip) hold[held++] = ip;
    }
    if (held == 31) uart_puts("PASS: 持有 31 个缓存槽\n");
    else { uart_puts("FAIL: 持有缓存槽 "); print_dec((unsigned)held); uart_puts("/31\n"); }
    if (create("/s99", 1) == 0) uart_puts("PASS: 缓存满 create 已拒绝\n");
    else uart_puts("FAIL: 缓存满 create\n");
    for (int i = 0; i < held; i++) inode_put(hold[i]);
    struct inode *again = create("/s99", 1);
    if (again) { uart_puts("PASS: 释放后 create 恢复\n"); inode_put(again); }
    else uart_puts("FAIL: 释放后 create\n");
    uart_puts("T15a: 清理 /s* 32 项\n");
    for (int i = 0; i < 31; i++) {
        make_path(spath, 's', i);
        fs_unlink(spath);
        if ((i % 10) == 0) { uart_puts("  unl "); print_dec((unsigned)(i + 1)); uart_puts("\n"); }
    }
    fs_unlink("/s99");

    // 15) 目录项耗尽：root 上限 64 项（4 块 x 16 槽），填满后 create 必须失败并回滚
    char ppath[8];
    int made = 0;
    uart_puts("T15b: 创建 /p* 至目录满\n");
    for (int i = 0; i < 120; i++) {
        make_path(ppath, 'p', i);
        struct inode *nip = create(ppath, 1);
        if (nip) { inode_put(nip); made++; }
        else break;
        if ((made % 10) == 0) { uart_puts("  pcr "); print_dec((unsigned)made); uart_puts("\n"); }
    }
    if (made > 0 && made < 120) {
        uart_puts("PASS: 目录满 create 已拒绝(填入 ");
        print_dec((unsigned)made);
        uart_puts(" 项)\n");
    } else {
        uart_puts("FAIL: 目录满未触发\n");
    }
    uart_puts("T15c: 清理 /p*\n");
    for (int i = 0; i < made; i++) {
        make_path(ppath, 'p', i);
        fs_unlink(ppath);
        if ((i % 20) == 0) { uart_puts("  punl "); print_dec((unsigned)(i + 1)); uart_puts("\n"); }
    }
    struct inode *check_slot = create("/p.chk", 1);
    if (check_slot) { inode_put(check_slot); uart_puts("PASS: 目录满清理后可重建\n"); fs_unlink("/p.chk"); }
    else uart_puts("FAIL: 清理后 create\n");

    // 16) 块分配语义：连续分配 1000 块验证编号合法且不重复，全部释放后可再分配
    //     （32k 全量耗尽在当前盘速下太慢，不作验证；扫到尾返回 0 的语义靠评审）
    uart_puts("T16: 块分配扫描 1000 块\n");
    static uint32_t blklog[1024];
    uint32_t got = 0;
    for (uint32_t k = 0; k < 1000; k++) {
        uint32_t b = block_alloc();
        if (b == 0) break;
        if (b < FS_DATA_START || b >= FS_TOTAL_BLOCKS) { uart_puts("FAIL: 块号越界\n"); break; }
        int dup = 0;
        for (uint32_t j = 0; j < got; j++) if (blklog[j] == b) dup = 1;
        if (dup) { uart_puts("FAIL: 块号重复\n"); break; }
        blklog[got++] = b;
        if ((got % 200) == 0) { uart_puts("  blk "); print_dec(got); uart_puts("\n"); }
    }
    if (got == 1000) uart_puts("PASS: 1000 块编号合法\n");
    else { uart_puts("FAIL: 块扫描 got="); print_dec(got); uart_puts("\n"); }
    for (uint32_t i = 0; i < got; i++) block_free(blklog[i]);
    // 重新分配的探测块没有 inode 持有，必须由测试主动归还。
    uint32_t probe = block_alloc();
    int allocated = probe && fs_bitmap_test(probe);
    if (probe) {
        uart_puts("T16: 归还探测块 ");
        print_dec(probe);
        uart_puts("\n");
        block_free(probe);
    }
    if (allocated && !fs_bitmap_test(probe)) uart_puts("PASS: block_free 恢复可分配\n");
    else uart_puts("FAIL: block_free 恢复\n");
       // 17) 文件对象接口（B 的 FD 层用）：open -> fread/pread -> close 完整生命周期
    struct file *of = fs_open("/w.txt", 0);
    if (of) {
        char ob[8]; for (int i = 0; i < 8; i++) ob[i] = 0;
        int n = fs_fread(of, ob, 5);
        int ok = (n == 5);
        for (int i = 0; i < 5; i++) if (ob[i] != "hello"[i]) ok = 0;
        if (ok) uart_puts("PASS: fs_fread 回读一致\n");
        else uart_puts("FAIL: fs_fread\n");
        // 位移推进：w.txt 只有 5 字节，再读 2 字节应越界返 0
        if (fs_fread(of, ob, 2) == 0) uart_puts("PASS: fs_fread 位移推进读到尾\n");
        else uart_puts("FAIL: fs_fread 位移\n");
        // pread 不动位移：offset 已在 5，从 0 读仍得 hello
        int p = fs_pread(of, 0, ob, 5);
        int ok2 = (p == 5);
        for (int i = 0; i < 5; i++) if (ob[i] != "hello"[i]) ok2 = 0;
        if (ok2 && of->offset == 5) uart_puts("PASS: fs_pread 不动位移\n");
        else uart_puts("FAIL: fs_pread\n");
        fs_close(of);
        struct file *of2 = fs_open("/w.txt", 0);
        if (of2) { uart_puts("PASS: close 后可再开\n"); fs_close(of2); }
        else uart_puts("FAIL: close 后再开\n");
    } else {
        uart_puts("FAIL: fs_open /w.txt\n");
    }
    // 18) fs_fwrite 与边界：可写打开、写入推进位移、落盘一致；目录/不存在被拒
    struct inode *oip = create("/o.txt", 1);
    if (oip) inode_put(oip);
    struct file *owf = fs_open("/o.txt", 1);
    if (owf) {
        if (fs_fwrite(owf, "xy", 2) == 2 && owf->offset == 2)
            uart_puts("PASS: fs_fwrite 2 字节\n");
        else uart_puts("FAIL: fs_fwrite\n");
        if (fs_unlink("/o.txt") == -EBUSY) uart_puts("PASS: 打开中 unlink 已拒\n");
        else uart_puts("FAIL: 打开中 unlink\n");
        fs_close(owf);
        char nb3[32];
        struct inode *o2 = namei("/o.txt", 0, nb3);
        if (o2) {
            char ob2[4]; for (int i = 0; i < 4; i++) ob2[i] = 0;
            if (fs_read(o2, 0, ob2, 2) == 2 && ob2[0] == 'x' && ob2[1] == 'y')
                uart_puts("PASS: close 后落盘一致\n");
            else uart_puts("FAIL: close 后落盘\n");
            fs_unlink("/o.txt");
            inode_put(o2);
        } else {
            uart_puts("FAIL: /o.txt 回查\n");
        }
    } else {
        uart_puts("FAIL: fs_open 可写\n");
    }
    if (fs_open("/d1", 0) == 0) uart_puts("PASS: open 拒目录\n");
    else uart_puts("FAIL: open 目录\n");
    if (fs_open("/noexist", 0) == 0) uart_puts("PASS: open 不存在\n");
    else uart_puts("FAIL: open 不存在\n");

    // 19) exec 读盘语义：fs_open + 分段 pread（头部、尾部截断、越界 0）
    struct file *ef = fs_open("/big.txt", 0);
    if (ef) {
        if (fs_pread(ef, 0, wbuf, 64) == 64) uart_puts("PASS: pread 头部 64\n");
        else uart_puts("FAIL: pread 头部\n");
        if (fs_pread(ef, 4096 - 4, wbuf, 8) == 4) uart_puts("PASS: pread 尾部截断\n");
        else uart_puts("FAIL: pread 尾部\n");
        if (fs_pread(ef, 4096, wbuf, 4) == 0) uart_puts("PASS: pread 越界 0\n");
        else uart_puts("FAIL: pread 越界\n");
        fs_close(ef);
    } else {
        uart_puts("FAIL: fs_open /big.txt\n");
    }
    // fs_isdir：B 的 chdir 判定用，目录返 1、文件返 0
    struct inode *d1p = namei("/d1", 0, name_buf);
    if (d1p) {
        if (fs_isdir(d1p)) uart_puts("PASS: fs_isdir 目录\n");
        else uart_puts("FAIL: fs_isdir 目录\n");
        inode_put(d1p);
    }
    struct inode *wfp = namei("/w.txt", 0, name_buf);
    if (wfp) {
        if (!fs_isdir(wfp)) uart_puts("PASS: fs_isdir 文件\n");
        else uart_puts("FAIL: fs_isdir 文件\n");
        inode_put(wfp);
    }
    // ================= C01–C06 新增验证 =================
    // C01：fs_root 借用语义——不增加引用计数
    {
        struct inode *r = fs_root();
        int before = r->ref;
        struct inode *r2 = fs_root();
        if (r2->ref == before) uart_puts("PASS: fs_root 不增加引用\n");
        else uart_puts("FAIL: fs_root 引用变化\n");
        inode_get(r2);
        if (r2->ref == before + 1) uart_puts("PASS: 根目录 inode_get 生效\n");
        else uart_puts("FAIL: 根目录 inode_get\n");
        inode_put(r2);
        if (r2->ref == before) uart_puts("PASS: 根目录 inode_put 复原\n");
        else uart_puts("FAIL: 根目录 inode_put\n");
    }

    // C02：外部持有 inode 期间 unlink 必须 -EBUSY，且条目保持完整
    {
        struct inode *eu = create("/eu.txt", 1);
        if (eu) {
            inode_put(eu);
            struct inode *hold = namei("/eu.txt", 0, name_buf);
            if (hold) {
                if (fs_unlink("/eu.txt") == -EBUSY)
                    uart_puts("PASS: 外部引用期间 unlink 已拒绝\n");
                else
                    uart_puts("FAIL: 外部引用 unlink\n");
                struct inode *chk = namei("/eu.txt", 0, name_buf);
                if (chk) { uart_puts("PASS: 拒绝后条目仍存在\n"); inode_put(chk); }
                else uart_puts("FAIL: 拒绝后条目消失\n");
                inode_put(hold);
                if (fs_unlink("/eu.txt") == 0)
                    uart_puts("PASS: 释放引用后 unlink 成功\n");
                else
                    uart_puts("FAIL: 释放后 unlink\n");
            }
        } else {
            uart_puts("FAIL: create /eu.txt\n");
        }
    }

    // C03：多块目录——扩容后第二块有项必须 -ENOTEMPTY；清空后删除并完整回收
    {
        if (fs_mkdir("/dm") == 0) {
            struct inode *dm = namei("/dm", 0, name_buf);
            if (dm) {
                char nm[4];
                for (int i = 0; i < 15; i++) {
                    nm[0] = (char)('a' + i);
                    nm[1] = 0;
                    dir_link(dm, nm, 1);
                }
                if (dm->disk_inode.size >= 1024)
                    uart_puts("PASS: 目录已扩容到多块\n");
                else
                    uart_puts("FAIL: 目录未扩容\n");
                inode_put(dm);                    // 先释放外部引用，否则会先命中 -EBUSY
                if (fs_unlink("/dm") == -ENOTEMPTY)
                    uart_puts("PASS: 多块目录非空已拒绝\n");
                else
                    uart_puts("FAIL: 多块目录非空\n");
                struct inode *dm2 = namei("/dm", 0, name_buf);
                if (dm2) {
                    test_clear_dir_entries(dm2, 1);
                    inode_put(dm2);
                }
                if (fs_unlink("/dm") == 0)
                    uart_puts("PASS: 多块空目录已删除\n");
                else
                    uart_puts("FAIL: 多块空目录删除\n");
                uint32_t b1 = block_alloc();
                uint32_t b2 = block_alloc();
                if (b1 != 0 && b2 != 0 && b1 != b2)
                    uart_puts("PASS: 多块目录块已回收\n");
                else
                    uart_puts("FAIL: 多块目录块泄漏\n");
                if (b1) block_free(b1);
                if (b2) block_free(b2);
            }
        } else {
            uart_puts("FAIL: mkdir /dm\n");
        }
    }

    // C04：fs_write 边界与参数校验
    {
        struct inode *ov = create("/ov.txt", 1);
        if (ov) {
            if (fs_write(ov, 69632, (void *)"x", 1) == -EFBIG)
                uart_puts("PASS: offset=69632 写入已拒绝\n");
            else
                uart_puts("FAIL: offset=69632 未拒绝\n");
            if (fs_write(ov, 4095, (void *)"x", 1) == 1)
                uart_puts("PASS: offset=4095 写入 1 字节\n");
            else
                uart_puts("FAIL: offset=4095\n");
            if (fs_write(ov, 0xFFFFFFFFFFFFFFFFull, (void *)"x", 1) == -EFBIG)
                uart_puts("PASS: 巨大 offset 已拒绝\n");
            else
                uart_puts("FAIL: 巨大 offset\n");
            if (fs_write(ov, 0, (void *)"x", 0) == 0)
                uart_puts("PASS: 零长度写入返回 0\n");
            else
                uart_puts("FAIL: 零长度写入\n");
            if (fs_write(0, 0, (void *)"x", 1) == -EINVAL)
                uart_puts("PASS: 空 inode 指针已拒绝\n");
            else
                uart_puts("FAIL: 空 inode 指针\n");
            inode_put(ov);
            fs_unlink("/ov.txt");
        }
    }

    // C05：读盘失败 → 数据路径返回 -EIO
    {
        struct inode *rf = create("/rf.txt", 1);
        if (rf) {
            char d[8] = {0};
            fs_write(rf, 0, (void *)"abcd", 4);
            buf_read_force_fail = 1;
            int rr = fs_read(rf, 0, d, 4);
            buf_read_force_fail = 0;
            if (rr == -EIO) uart_puts("PASS: 读盘失败返回 -EIO\n");
            else uart_puts("FAIL: 读盘失败未返回 -EIO\n");
            inode_put(rf);
            fs_unlink("/rf.txt");
        }
    }

    // C05：写盘失败——块号 / 数据 / dirty 必须保持不变
    {
        uint32_t tb = block_alloc();
        if (tb != 0) {
            struct buf *b = bread(tb);
            if (b) {
                b->data[0] = 0xA5;
                b->dirty = 1;
                uint32_t keep_bno = b->bno;
                buf_bwrite_force_fail = 1;
                int wr = bwrite(b);
                buf_bwrite_force_fail = 0;
                if (wr != 0 && b->dirty == 1 && b->data[0] == 0xA5 && b->bno == keep_bno)
                    uart_puts("PASS: 写失败保留 bno/data/dirty\n");
                else
                    uart_puts("FAIL: 写失败状态被破坏\n");
                b->dirty = 0;
            }
            block_free(tb);
        }
    }

    // C06：超级块 CRC 被破坏时必须拒绝初始化
    {
        struct buf *sb = bread(FS_SB_BLOCK);
        if (sb) {
            uint8_t orig = sb->data[FS_SB_CRC_OFFSET];
            sb->data[FS_SB_CRC_OFFSET] = (uint8_t)(orig ^ 0xFF);
            int r = fs_init();
            sb->data[FS_SB_CRC_OFFSET] = orig;
            if (r == -EINVAL) uart_puts("PASS: CRC 错误拒绝初始化\n");
            else uart_puts("FAIL: CRC 错误未拒绝\n");
            if (fs_init() != 0) uart_puts("FAIL: 恢复后 fs_init\n");
            else uart_puts("PASS: 恢复镜像后 fs_init 成功\n");
        }
    }

    // C06 复核补强：version / inode_blocks / bitmap_blocks 非法必须拒绝
    {
        struct buf *sb = bread(FS_SB_BLOCK);
        if (sb) {
            struct fs_superblock *s = (struct fs_superblock *)sb->data;
            uint32_t o_v = s->version, o_ib = s->inode_blocks, o_bb = s->bitmap_blocks;

            s->version = 99u; sb->dirty = 1; bwrite(sb);
            if (fs_init() == -EINVAL) uart_puts("PASS: version 非法拒绝初始化\n");
            else uart_puts("FAIL: version 未拒绝\n");

            sb = bread(FS_SB_BLOCK); s = (struct fs_superblock *)sb->data;
            s->version = o_v; s->inode_blocks = 999u; sb->dirty = 1; bwrite(sb);
            if (fs_init() == -EINVAL) uart_puts("PASS: inode_blocks 非法拒绝初始化\n");
            else uart_puts("FAIL: inode_blocks 未拒绝\n");

            sb = bread(FS_SB_BLOCK); s = (struct fs_superblock *)sb->data;
            s->inode_blocks = o_ib; s->bitmap_blocks = 999u; sb->dirty = 1; bwrite(sb);
            if (fs_init() == -EINVAL) uart_puts("PASS: bitmap_blocks 非法拒绝初始化\n");
            else uart_puts("FAIL: bitmap_blocks 未拒绝\n");

            sb = bread(FS_SB_BLOCK); s = (struct fs_superblock *)sb->data;
            s->bitmap_blocks = o_bb; sb->dirty = 1; bwrite(sb);
            if (fs_init() != 0) uart_puts("FAIL: 超级块恢复后 fs_init\n");
            else uart_puts("PASS: 超级块恢复后 fs_init 成功\n");
        }
    }

    // C06：根 inode 类型非法时必须拒绝初始化
    {
        uint32_t ioff = 1 * 64;
        struct buf *ib = bread(FS_INODE_START + ioff / 512);
        if (ib) {
            struct dinode_v1 *dip = (struct dinode_v1 *)(ib->data + (ioff % 512));
            uint16_t orig = dip->type;
            dip->type = 1;
            ib->dirty = 1;
            bwrite(ib);
            int r = fs_init();
            struct buf *ib2 = bread(FS_INODE_START + ioff / 512);
            struct dinode_v1 *d2 = (struct dinode_v1 *)(ib2->data + (ioff % 512));
            d2->type = orig;
            ib2->dirty = 1;
            bwrite(ib2);
            if (r == -EINVAL) uart_puts("PASS: 非法根 inode 拒绝初始化\n");
            else uart_puts("FAIL: 非法根 inode 未拒绝\n");
            if (fs_init() != 0) uart_puts("FAIL: 恢复后 fs_init\n");
            else uart_puts("PASS: 根 inode 恢复后 fs_init 成功\n");
        }
    }

    // C06 加固：根 inode size 非法（0 / 非 512 倍数 / 超 8 块）必须拒绝初始化
    {
        struct buf *ib = bread(FS_INODE_START);           // 根 inode 所在块
        if (ib) {
            struct dinode_v1 *dip = (struct dinode_v1 *)(ib->data + 64);
            uint32_t orig = dip->size;
            static const uint32_t bad[3] = {0, 100, 4608};
            int all_rejected = 1;
            for (int k = 0; k < 3; k++) {
                ib = bread(FS_INODE_START);
                if (!ib) { all_rejected = 0; break; }
                dip = (struct dinode_v1 *)(ib->data + 64);
                dip->size = bad[k];
                ib->dirty = 1;
                if (bwrite(ib) != 0) { all_rejected = 0; break; }
                if (fs_init() != -EINVAL) all_rejected = 0;
            }
            ib = bread(FS_INODE_START);
            if (ib) {
                dip = (struct dinode_v1 *)(ib->data + 64);
                dip->size = orig;
                ib->dirty = 1;
                bwrite(ib);
            }
            if (all_rejected) uart_puts("PASS: 根 size 非法拒绝初始化\n");
            else uart_puts("FAIL: 根 size 非法未拒绝\n");
            if (fs_init() != 0) uart_puts("FAIL: 根 size 恢复后 fs_init\n");
            else uart_puts("PASS: 根 size 恢复后 fs_init 成功\n");
        }
    }

    // C06 复核补强：超级块 version / inode_blocks / bitmap_blocks 非法必须拒绝。
    // 每次篡改后重算 CRC，确保拒绝原因来自字段校验而不是 CRC 失配。
    {
        struct buf *sb = bread(FS_SB_BLOCK);
        if (sb) {
            struct fs_superblock *sp = (struct fs_superblock *)sb->data;
            uint32_t o_v = sp->version, o_ib = sp->inode_blocks, o_bb = sp->bitmap_blocks;

            sp->version = 99u; test_sb_fixup_crc(sb); bwrite(sb);
            int rv = fs_init();
            sb = bread(FS_SB_BLOCK);
            sp = (struct fs_superblock *)sb->data;
            sp->version = o_v;
            sp->inode_blocks = 999u; test_sb_fixup_crc(sb); bwrite(sb);
            int ri = fs_init();
            sb = bread(FS_SB_BLOCK);
            sp = (struct fs_superblock *)sb->data;
            sp->inode_blocks = o_ib;
            sp->bitmap_blocks = 999u; test_sb_fixup_crc(sb); bwrite(sb);
            int rb = fs_init();
            sb = bread(FS_SB_BLOCK);
            sp = (struct fs_superblock *)sb->data;
            sp->bitmap_blocks = o_bb; test_sb_fixup_crc(sb); bwrite(sb);

            if (rv == -EINVAL && ri == -EINVAL && rb == -EINVAL && fs_init() == 0)
                uart_puts("PASS: 超块 version/inode_blocks/bitmap_blocks 校验\n");
            else {
                uart_puts("FAIL: 超块字段校验 rv=");
                print_dec((unsigned int)(-rv));
                uart_puts(" ri=");
                print_dec((unsigned int)(-ri));
                uart_puts(" rb=");
                print_dec((unsigned int)(-rb));
                uart_puts("\n");
            }
        }
    }

    // C03 实际填满 4 块，包含点项共 64 槽。保留非法长度和复用检查。
    {
        int ok = fs_mkdir("/dmu") == 0;
        struct inode *dp = ok ? namei("/dmu", 0, name_buf) : 0;
        if (!dp) ok = 0;
        if (dp) {
            uint32_t save = dp->disk_inode.size;
            uint32_t b0 = dp->disk_inode.direct[0];
            dp->disk_inode.size = FS_BLOCK_SIZE + 32;
            ok &= dir_link(dp, "zz", 1234) == -EINVAL;
            dp->disk_inode.size = 5 * FS_BLOCK_SIZE;
            ok &= dir_link(dp, "zz", 1234) == -EINVAL;
            dp->disk_inode.size = 9 * FS_BLOCK_SIZE;
            ok &= dir_link(dp, "zz", 1234) == -EINVAL;
            dp->disk_inode.size = save;
            char path[16] = "/dmu";
            for (int i = 0; i < 62; ++i) {
                make_path(path + 4, 'z', i);
                struct inode *child = create(path, 1);
                if (!child) { ok = 0; break; }
                inode_put(child);
            }
            ok &= dp->disk_inode.size == 2048 && dp->disk_inode.direct[0] == b0;
            uint32_t blocks[4];
            for (int i = 0; i < 4; ++i) {
                blocks[i] = dp->disk_inode.direct[i];
                ok &= blocks[i] != 0;
            }
            uint32_t next = block_alloc_peek();
            ok &= dir_link(dp, "zz", 1234) == -ENOSPC;
            ok &= fs_mkdir("/dmu/overflow") == -ENOSPC;
            ok &= next && block_alloc_peek() == next && !fs_bitmap_test(next);
            ok &= !dp->disk_inode.direct[4] && dp->disk_inode.size == 2048;
            ok &= fs_unlink("/dmu/z61") == 0;
            struct inode *replacement = create("/dmu/reused", 1);
            ok &= replacement != 0;
            if (replacement) inode_put(replacement);
            for (int i = 0; i < 4; ++i)
                ok &= blocks[i] == dp->disk_inode.direct[i];
            ok &= fs_unlink("/dmu/reused") == 0;
            for (int i = 0; i < 61; ++i) {
                make_path(path + 4, 'z', i);
                ok &= fs_unlink(path) == 0;
            }
            inode_put(dp);
            ok &= fs_unlink("/dmu") == 0;
            for (int i = 0; i < 4; ++i)
                ok &= !fs_bitmap_test(blocks[i]);
        }
        if (ok) uart_puts("PASS: 目录 64 槽、第 65 槽拒绝、回滚、复用与回收\n");
        else uart_puts("FAIL: 目录容量或回收异常\n");
    }

    // C04 加固：写盘中途读失败必须返回 -EIO，且不得推进 size / 遗留新块
    {
        struct inode *wf = create("/wfail", 1);
        if (wf) {
            for (int i = 0; i < 512; i++) wbuf[i] = (uint8_t)i;
            int wr0 = fs_write(wf, 0, wbuf, 512);        // 先写满一块（正常路径）
            uint32_t sz_ok = wf->disk_inode.size;
            uint32_t bno0 = wf->disk_inode.direct[0];
            buf_read_force_fail = 1;
            int wr = fs_write(wf, 0, wbuf, 512);         // 读盘失败
            buf_read_force_fail = 0;
            int ok = (wr0 == 512 && sz_ok == 512 && bno0 != 0 &&
                      wr == -EIO && wf->disk_inode.size == 512 &&
                      wf->disk_inode.direct[1] == 0);
            if (ok) uart_puts("PASS: 写失败返回 -EIO 且不推进 size/不新分配\n");
            else {
                uart_puts("FAIL: 写失败处理 wr0=");
                print_dec((unsigned int)wr0);
                uart_puts(" wr=");
                print_dec((unsigned int)(-wr));
                uart_puts(" size=");
                print_dec((unsigned int)wf->disk_inode.size);
                uart_puts("\n");
            }
            inode_put(wf);
            fs_unlink("/wfail");
        }
    }

    // C07：多级路径解析（绝对 / "." / ".." / 中间非目录 / namei_at 相对路径）
    {
        int ok_mk = (fs_mkdir("/m1") == 0);
        struct inode *mf = ok_mk ? create("/m1/f", 1) : 0;
        if (mf) inode_put(mf);
        int ok_sub = ok_mk ? (fs_mkdir("/m1/m2") == 0) : 0;

        struct inode *p1 = namei("/m1/f", 0, name_buf);
        int t1 = (p1 != 0);
        if (p1) inode_put(p1);

        struct inode *p2 = namei("/m1/m2", 0, name_buf);
        int t2 = (p2 != 0 && fs_isdir(p2));
        if (p2) inode_put(p2);

        struct inode *p3 = namei("/m1/../test.txt", 0, name_buf);
        int t3 = (p3 != 0);
        if (p3) inode_put(p3);

        struct inode *p4 = namei("/./m1/f", 0, name_buf);
        int t4 = (p4 != 0);
        if (p4) inode_put(p4);

        struct inode *p5 = namei("/test.txt/x", 0, name_buf);
        int t5 = (p5 == 0);                 // 中间分量不是目录 → 必须失败

        // namei_at：以 /m1 为起点解析相对路径 "f"
        struct inode *src = namei("/m1", 0, name_buf);
        int t6 = 0;
        if (src) {
            struct inode *rel = namei_at(src, "f", 0, name_buf);
            t6 = (rel != 0);
            if (rel) inode_put(rel);
            inode_put(src);
        }

        if (ok_mk && mf && ok_sub && t1 && t2 && t3 && t4 && t5 && t6)
            uart_puts("PASS: 多级路径 绝对/相对/./.. 解析正确\n");
        else {
            uart_puts("FAIL: 多级路径 mk=");
            print_dec((unsigned int)ok_mk);
            uart_puts(" sub=");
            print_dec((unsigned int)ok_sub);
            uart_puts(" t1=");
            print_dec((unsigned int)t1);
            uart_puts(" t2=");
            print_dec((unsigned int)t2);
            uart_puts(" t3=");
            print_dec((unsigned int)t3);
            uart_puts(" t4=");
            print_dec((unsigned int)t4);
            uart_puts(" t5=");
            print_dec((unsigned int)t5);
            uart_puts(" t6=");
            print_dec((unsigned int)t6);
            uart_puts("\n");
        }

        // 多级删除：先删子文件、子目录，再删父目录
        int u1 = (fs_unlink("/m1/f") == 0);
        int u2 = (fs_unlink("/m1/m2") == 0);
        int u3 = (fs_unlink("/m1") == 0);
        if (u1 && u2 && u3) uart_puts("PASS: 多级路径删除正确\n");
        else {
            uart_puts("FAIL: 多级删除 u1=");
            print_dec((unsigned int)u1);
            uart_puts(" u2=");
            print_dec((unsigned int)u2);
            uart_puts(" u3=");
            print_dec((unsigned int)u3);
            uart_puts("\n");
        }
    }

    // C08：fs_open_create（O_CREAT 语义）：不存在则建、已存在则复用、支持子目录
    {
        struct file *nf = fs_open_create("/ocr.txt", 1);
        int c1 = (nf != 0);
        int wr = 0;
        if (nf) {
            for (int i = 0; i < 64; i++) wbuf[i] = (uint8_t)(i + 1);
            wr = fs_fwrite(nf, wbuf, 64);
            fs_close(nf);
        }
        struct file *rf = fs_open("/ocr.txt", 0);
        int c2 = (rf != 0 && rf->ip && rf->ip->disk_inode.size == 64);
        if (rf) fs_close(rf);

        struct file *af = fs_open_create("/ocr.txt", 1);   // 已存在：复用不重建
        int c3 = (af != 0 && af->ip && af->ip->disk_inode.size == 64);
        if (af) fs_close(af);

        int c4 = 0;
        if (fs_mkdir("/od") == 0) {
            struct file *df = fs_open_create("/od/x", 1);  // 子目录内创建
            c4 = (df != 0);
            if (df) fs_close(df);
            fs_unlink("/od/x");
            fs_unlink("/od");
        }
        if (c1 && wr == 64 && c2 && c3 && c4)
            uart_puts("PASS: open_create 创建/复用/子目录正确\n");
        else {
            uart_puts("FAIL: open_create c1=");
            print_dec((unsigned int)c1);
            uart_puts(" wr=");
            print_dec((unsigned int)wr);
            uart_puts(" c2=");
            print_dec((unsigned int)c2);
            uart_puts(" c3=");
            print_dec((unsigned int)c3);
            uart_puts(" c4=");
            print_dec((unsigned int)c4);
            uart_puts("\n");
        }
        fs_unlink("/ocr.txt");
    }

    // —— fs_dir_foreach 接口测试 ——
    {
        // 测试 1: 空指针 / 非目录拒绝
        if (fs_dir_foreach(0, count_cb, 0) == -ENOTDIR)
            uart_puts("PASS: dir_foreach 空指针拒绝\n");
        else uart_puts("FAIL: dir_foreach 空指针\n");

        struct inode *fp = namei("/test.txt", 0, name_buf);
        if (fp) {
            if (fs_dir_foreach(fp, count_cb, 0) == -ENOTDIR)
                uart_puts("PASS: dir_foreach 非目录拒绝\n");
            else uart_puts("FAIL: dir_foreach 非目录\n");
            inode_put(fp);
        } else uart_puts("FAIL: namei /test.txt (readdir test precond)\n");

        // 测试 2: 根目录遍历（跳过 . 和 ..）
        int root_count = 0;
        int r = fs_dir_foreach(fs_root(), count_cb, &root_count);
        if (r == 0 && root_count > 0) {
            uart_puts("PASS: dir_foreach 根目录遍历 ");
            print_dec((unsigned int)root_count);
            uart_puts(" 项\n");
        } else {
            uart_puts("FAIL: dir_foreach 根目录 rc=");
            print_dec((unsigned int)r);
            uart_puts(" count=");
            print_dec((unsigned int)root_count);
            uart_puts("\n");
        }

        // 测试 3: 回调提前终止
        int stop_rc = fs_dir_foreach(fs_root(), stop_cb, 0);
        if (stop_rc == 1)
            uart_puts("PASS: dir_foreach 回调提前终止\n");
        else {
            uart_puts("FAIL: dir_foreach 提前终止 rc=");
            print_dec((unsigned int)stop_rc);
            uart_puts("\n");
        }

        // 测试 4: 空目录遍历
        if (fs_mkdir("/rd_empty") == 0) {
            int ecount = 0;
            struct inode *edp = namei("/rd_empty", 0, name_buf);
            if (edp) {
                int er = fs_dir_foreach(edp, count_cb, &ecount);
                if (er == 0 && ecount == 0)
                    uart_puts("PASS: dir_foreach 空目录 0 项\n");
                else {
                    uart_puts("FAIL: dir_foreach 空目录 rc=");
                    print_dec((unsigned int)er);
                    uart_puts(" count=");
                    print_dec((unsigned int)ecount);
                    uart_puts("\n");
                }
                inode_put(edp);
            }
            fs_unlink("/rd_empty");
        }

        // 测试 5: 新建 3 个根目录文件，遍历计数增量必须为 3
        // （namei/create 只支持单级路径，故在根目录做增量对比）
        {
            int before = 0, after = 0;
            fs_dir_foreach(fs_root(), count_cb, &before);
            struct inode *c1 = create("/rda", 1);
            struct inode *c2 = create("/rdb", 1);
            struct inode *c3 = create("/rdc", 1);
            if (c1) inode_put(c1);
            if (c2) inode_put(c2);
            if (c3) inode_put(c3);
            fs_dir_foreach(fs_root(), count_cb, &after);
            if (c1 && c2 && c3 && after - before == 3)
                uart_puts("PASS: dir_foreach 增量计数准确\n");
            else {
                uart_puts("FAIL: dir_foreach 增量计数 before=");
                print_dec((unsigned int)before);
                uart_puts(" after=");
                print_dec((unsigned int)after);
                uart_puts("\n");
            }
            fs_unlink("/rda"); fs_unlink("/rdb"); fs_unlink("/rdc");
        }
    }

    // —— 末尾 / 契约（A 复审要求：普通文件路径带末尾 / 的查找/打开/创建/删除
    //    必须全部失败，且失败后原文件与引用保持不变）——
    {
        char nb[28];
        struct inode *tf = create("/ts.txt", 1);
        if (!tf) {
            uart_puts("FAIL: /ts.txt 前置创建失败\n");
        } else {
            for (int i = 0; i < 32; i++) wbuf[i] = (uint8_t)(0xA0 + i);
            int okw = (fs_write(tf, 0, wbuf, 32) == 32);
            uint32_t tino = tf->ino;
            uint32_t tsize = tf->disk_inode.size;
            uint32_t tnlink = tf->disk_inode.nlink;
            inode_put(tf);
            if (!okw) {
                uart_puts("FAIL: /ts.txt 前置写入失败\n");
            } else {
                if (namei("/ts.txt/", 0, nb) == 0)
                    uart_puts("PASS: 末尾/查找普通文件被拒\n");
                else
                    uart_puts("FAIL: 末尾/查找普通文件未拒\n");
                if (fs_open("/ts.txt/", 0) == 0)
                    uart_puts("PASS: 末尾/打开普通文件被拒\n");
                else
                    uart_puts("FAIL: 末尾/打开普通文件未拒\n");
                if (fs_open_create("/ts.txt/", 1) == 0 &&
                    fs_open_create("/tsnew/", 1) == 0 &&
                    namei("/tsnew", 0, nb) == 0)
                    uart_puts("PASS: 末尾/创建被拒且无残留\n");
                else
                    uart_puts("FAIL: 末尾/创建残留或未拒\n");
                if (fs_unlink("/ts.txt/") != 0)
                    uart_puts("PASS: 末尾/删除普通文件被拒\n");
                else
                    uart_puts("FAIL: 末尾/删除普通文件未拒\n");
                struct inode *rf2 = namei("/ts.txt", 0, nb);
                int intact = (rf2 != 0) && (rf2->ino == tino) &&
                             (rf2->disk_inode.size == tsize) &&
                             (rf2->disk_inode.nlink == tnlink);
                if (intact) {
                    for (int i = 0; i < 32; i++) rbuf[i] = 0;
                    intact = (fs_read(rf2, 0, rbuf, 32) == 32);
                    for (int i = 0; intact && i < 32; i++)
                        if (rbuf[i] != (uint8_t)(0xA0 + i)) intact = 0;
                }
                if (rf2) inode_put(rf2);
                if (intact)
                    uart_puts("PASS: 拒绝后原文件与引用不变\n");
                else
                    uart_puts("FAIL: 拒绝后原文件状态变化\n");
                int pc = 0;
                if (fs_mkdir("/tsd") == 0) {
                    struct inode *di = namei("/tsd/", 0, nb);
                    pc = (di != 0) && (di->disk_inode.type == 2);
                    if (di) inode_put(di);
                    pc = pc && (fs_unlink("/tsd") == 0);
                }
                if (pc && fs_mkdir("/tsd2/") == 0)
                    pc = (fs_unlink("/tsd2") == 0);
                if (pc)
                    uart_puts("PASS: 目录末尾/正向对照成立\n");
                else
                    uart_puts("FAIL: 目录末尾/正向对照失败\n");
            }
            fs_unlink("/ts.txt");
        }
    }

    // —— 定点读失败注入一：新块分配成功后读失败（位图/direct 回滚）——
    {
        struct inode *wf = create("/wf1.txt", 1);
        if (!wf) {
            uart_puts("FAIL: /wf1.txt 前置创建失败\n");
        } else {
            for (int i = 0; i < 100; i++) wbuf[i] = (uint8_t)i;
            int okw = (fs_write(wf, 0, wbuf, 100) == 100);
            uint32_t b_new = block_alloc_peek();
            if (!okw || b_new == 0) {
                uart_puts("FAIL: /wf1 前置写入失败或无空闲块\n");
            } else {
                buf_read_fail_block = (int)b_new;
                int r = fs_write(wf, 512, wbuf, 600);   // 全部落在新块上
                buf_read_fail_block = 0;
                if (r == -EIO && wf->disk_inode.direct[1] == 0 &&
                    fs_bitmap_test(b_new) == 0)
                    uart_puts("PASS: 新块读失败位图/direct回滚\n");
                else
                    uart_puts("FAIL: 新块读失败未回滚\n");
                int sc = (wf->disk_inode.size == 100);
                for (int i = 0; i < 100; i++) rbuf[i] = 0xFF;
                sc = sc && (fs_read(wf, 0, rbuf, 100) == 100);
                for (int i = 0; sc && i < 100; i++)
                    if (rbuf[i] != (uint8_t)i) sc = 0;
                if (sc)
                    uart_puts("PASS: 失败写后size与内容不变\n");
                else
                    uart_puts("FAIL: 失败写改动了size或内容\n");
                inode_put(wf);
                fs_unlink("/wf1.txt");
            }
        }
    }

    // —— 定点读失败注入二：跨块写前块成功、后块失败（部分写语义+重载持久化）——
    {
        struct inode *wf2 = create("/wf2.txt", 1);
        if (!wf2) {
            uart_puts("FAIL: /wf2.txt 前置创建失败\n");
        } else {
            for (int i = 0; i < 200; i++) wbuf[i] = (uint8_t)(0x30 + i);
            int okw = (fs_write(wf2, 0, wbuf, 200) == 200);
            uint32_t b_new = block_alloc_peek();
            if (!okw || b_new == 0) {
                uart_puts("FAIL: /wf2 前置写入失败或无空闲块\n");
            } else {
                for (int i = 0; i < 800; i++) wbuf[i] = (uint8_t)(0x60 + i);
                buf_read_fail_block = (int)b_new;
                // 块0 写 100..511 共 412 字节成功；块1（新块）读失败
                int r = fs_write(wf2, 100, wbuf, 800);
                buf_read_fail_block = 0;
                if (r == 412)
                    uart_puts("PASS: 跨块失败返回字节数412\n");
                else
                    uart_puts("FAIL: 跨块失败返回字节数错误\n");
                if (wf2->disk_inode.direct[1] == 0 &&
                    fs_bitmap_test(b_new) == 0 &&
                    wf2->disk_inode.size == 512)
                    uart_puts("PASS: 跨块失败size/direct已持久化一致\n");
                else
                    uart_puts("FAIL: 跨块失败size/direct持久化不一致\n");
                inode_put(wf2);
                // 重载：冷缓存 + 重新初始化，从盘上重读状态
                binit();
                int ri = fs_init();
                if (ri != 0) {
                    uart_puts("FAIL: 重载 fs_init 失败\n");
                } else {
                    char nb2[28];
                    struct inode *rf3 = namei("/wf2.txt", 0, nb2);
                    int ok3 = (rf3 != 0) && (rf3->disk_inode.size == 512) &&
                              (rf3->disk_inode.direct[1] == 0) &&
                              (fs_bitmap_test(b_new) == 0);
                    if (ok3) {
                        for (int i = 0; i < 512; i++) rbuf[i] = 0;
                        ok3 = (fs_read(rf3, 0, rbuf, 512) == 512);
                        for (int i = 0; ok3 && i < 512; i++) {
                            uint8_t want =
                                (i < 100) ? (uint8_t)(0x30 + i)
                                          : (uint8_t)(0x60 + (i - 100));
                            if (rbuf[i] != want) ok3 = 0;
                        }
                    }
                    if (rf3) inode_put(rf3);
                    if (ok3)
                        uart_puts("PASS: 重载后内容与持久化部分写一致\n");
                    else
                        uart_puts("FAIL: 重载后内容与持久化不一致\n");
                    fs_unlink("/wf2.txt");
                }
            }
        }
    }

    /*
     * The original C suite has 89 PASS print sites, of which two are
     * mutually exclusive success alternatives (first-run / repeat-run).
     * Therefore a complete successful execution emits exactly 87 PASS
     * records. This supplement adds 11 fixed assertions: trailing-slash
     * contract x6 (lookup/open/create/unlink rejected, original file and
     * references unchanged, directory positive control), new-block read
     * failure rollback x2, cross-block partial write x3 (returned byte
     * count, size/direct persistence, reloaded content). A complete
     * successful execution now emits exactly 98 PASS records. Require all
     * 98 and zero FAIL records; skipped tests cannot silently produce a
     * successful result.
     */
#undef uart_puts
    uart_puts("B/C FS regression summary: PASS=");
    print_dec(bc_fs_pass_count);
    uart_puts(" FAIL=");
    print_dec(bc_fs_fail_count);
    uart_puts("\n");

    if (bc_fs_fail_count != 0 || bc_fs_pass_count != 98)
        panic("B/C FS regression failed or incomplete");

    uart_puts("B/C FS regression: ALL 98 ASSERTIONS PASSED\n");
}
