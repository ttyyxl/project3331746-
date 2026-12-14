#include <kernel/fs.h>
#include <kernel/mm.h>
#include <kernel/block.h>
#include <kernel/buf.h>
#include <stdint.h>
#include <kernel/arch.h>
#include <kernel/panic.h>
#include <kernel/uart.h>
#include <uapi/errno.h>

#ifdef TEST_PAGE
void page_selftest(void);
#endif

#ifdef TEST_PT
void pt_selftest(void);
#endif

#ifdef TEST_ASPACE
void aspace_selftest(void);
#endif

static uint64_t read_sstatus(void)
{
    uint64_t value;
    __asm__ volatile("csrr %0, sstatus"
                     : "=r"(value) : : "memory");
    return value;
}

static void irq_selftest(void)
{
    /*
     * This early test requires every supervisor interrupt source disabled.
     * entry.S clears sie; trap handling is not installed yet.
     */
    uint64_t sources;
    __asm__ volatile("csrr %0, sie" : "=r"(sources));
    if (sources != 0)
        panic("IRQ test requires sie=0");

    uint64_t original = arch_irq_save();

    /* Already-disabled entry and nested save/restore. */
    uint64_t outer = arch_irq_save();
    uint64_t inner = arch_irq_save();
    if (outer != 0 || inner != 0)
        panic("IRQ disabled save failed");

    arch_irq_restore(inner);
    arch_irq_restore(outer);
    if (read_sstatus() & ARCH_SSTATUS_SIE)
        panic("IRQ disabled restore failed");

    /*
     * Temporarily enable global SIE with sie=0:
     * no supervisor interrupt source can be delivered.
     */
    arch_irq_restore(ARCH_SSTATUS_SIE);
    if (!(read_sstatus() & ARCH_SSTATUS_SIE))
        panic("IRQ enable failed");

    outer = arch_irq_save();
    inner = arch_irq_save();
    if (outer != ARCH_SSTATUS_SIE || inner != 0)
        panic("IRQ enabled save failed");

    arch_irq_restore(inner);
    if (read_sstatus() & ARCH_SSTATUS_SIE)
        panic("IRQ nested restore enabled too early");

    arch_irq_restore(outer);
    if (!(read_sstatus() & ARCH_SSTATUS_SIE))
        panic("IRQ outer restore failed");

    arch_irq_restore(original);
    uart_puts("IRQ save/restore selftest: OK\n");
}

// —— 以下是第二阶段验证用临时辅助（收尾时可删） ——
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
void kernel_main(uint64_t hart_id, uint64_t dtb_addr)
{
    uart_puts("\nLitheOS boot\n");

    if (hart_id != 0)
        panic("expected hart 0");

    uart_puts("Boot hart: 0\n");
    uart_puts("Kernel entered S-mode via OpenSBI\n");
    uart_puts("UART polling output: OK\n");

    irq_selftest();
    page_init(dtb_addr);
    if (block_init() == 0) {
        binit();
        fs_init();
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

    // 4) 路径边界：多级路径 / 空路径 / 超长文件名必须被拒绝
    char nb2[32];
    if (namei("/a/b", 0, nb2) == 0) uart_puts("PASS: 多级路径已拒绝\n");
    else uart_puts("FAIL: 多级路径未被拒绝\n");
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

    // 7) 非空目录 unlink 必须失败：先 mkdir /d2 再借内部接口塞一项
    //    （本阶段还没有"在子目录里建文件"的能力，只能用 dir_link 制造条件）
    if (fs_mkdir("/d2") == 0) {
        struct inode *d2 = namei("/d2", 0, name_buf);
        if (d2) {
            dir_link(d2, "inner", 1);
            inode_put(d2);
        }
    }
    if (fs_unlink("/d2") == -ENOTEMPTY) uart_puts("PASS: unlink 非空目录已拒绝\n");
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
        uart_puts("HB1: block and buffer cache ready\n");
    } else {
        uart_puts("HB1: block device unavailable\n");
    }
    uart_puts("Page allocator initialized\n");

#ifdef TEST_ASPACE
    aspace_selftest();
#endif

#ifdef TEST_PT
    pt_selftest();
#endif

#ifdef TEST_PAGE
    page_selftest();
#endif

#ifdef TEST_PAGE_DOUBLE_FREE
    void *page = page_alloc();
    if (page == 0)
        panic("negative test allocation failed");
    page_free(page);
    uart_puts("TEST: triggering double free\n");
    page_free(page);
    panic("TEST FAILED: double free returned");
#endif

#ifdef TEST_PAGE_INVALID_FREE
    uart_puts("TEST: triggering invalid free\n");
    page_free((void *)(uintptr_t)0x80000000UL);
    panic("TEST FAILED: invalid free returned");
#endif

#ifdef TEST_PANIC
    panic("intentional panic test");
#endif

    uart_puts("Early platform interfaces: OK\n");

    for (;;) {
        __asm__ volatile("wfi");
    }
}
