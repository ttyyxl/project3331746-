#include <kernel/block.h>
#include "kernel/proc.h"
#include "kernel/pipe.h"
#include "kernel/uart.h"
#include "kernel/uart_rx.h"
#include "kernel/sync.h"
#include "kernel/journal.h"
#include "kernel/fs.h"
#include "kernel/buf.h"
#include "kernel/panic.h"
#include "uapi/errno.h"
#include <stdint.h>
/* 挂载在调度前独占执行。进程进入后，整次操作共享一把可睡眠锁。
 * 内部调用走已持锁的私有函数，避免重复获取同一把锁。 */
static struct mutex fs_lock;
static struct proc *fs_owner;
/* 旧分配器返回块号或指针，无法直接传递负错误码。首次错误只在本次
 * fs_lock 临界区内有效。调度前挂载和探针在单 hart 上独占运行。 */
static int meta_error;

static int meta_fail(int rc) {
    if (!meta_error) meta_error = rc;
    return meta_error;
}

static void fs_enter(void) {
    struct proc *p = proc_current();
    if (!p) { meta_error = 0; return; }
    if (fs_owner == p) panic("文件系统入口递归调用");
    mutex_lock(&fs_lock);
    fs_owner = p;
    meta_error = 0;
}

static void fs_leave(void) {
    meta_error = 0;
    if (!fs_owner) return;
    if (fs_owner != proc_current()) panic("文件系统锁所有者错误");
    fs_owner = 0;
    mutex_unlock(&fs_lock);
}

static struct inode *create_tx_locked(char *path, uint16_t type);
static int write_tx_locked(struct inode *ip, uint64_t offset, void *src, uint32_t n);

static void iupdate(struct inode *ip);      // 前向声明，定义在文件后部
static struct inode* path_parent(struct inode *start, char *path, char *name,
                                 int last_may_be_missing);
// 自己实现，因为裸机没有 string.h
static int strncmp(const char *s1, const char *s2, uint32_t n) {
    for (uint32_t i = 0; i < n; i++) {
        if (s1[i] != s2[i]) return s1[i] - s2[i];
        if (s1[i] == 0) return 0;
    }
    return 0;
}

static char *strncpy(char *dest, const char *src, uint32_t n) {
    uint32_t i;
    for (i = 0; i < n && src[i] != '\0'; i++) {
        dest[i] = src[i];
    }
    for ( ; i < n; i++) {
        dest[i] = '\0';
    }
    return dest;
}

static struct inode inode_table[MAX_INODES];
enum { FILE_COUNT = 128 };
static struct file file_table[FILE_COUNT];
static struct mutex io_locks[FILE_COUNT];
static struct pipe *pipes[FILE_COUNT];
static struct spinlock table_lock;
static uint64_t logical_bytes;
static unsigned exec_refs[FS_INODE_COUNT];
static struct inode *root_inode = 0; // 根目录；由 fs_init 持有永久引用（ref 恒 >= 1）

/* 成功取得一个引用及内容锁。读者显式释放，写者经 store_meta 释放。 */
static struct buf *hold_meta(uint32_t bno) {
    struct buf *b;
    int rc = buf_hold(bno, &b);
    if (rc) {
        meta_fail(rc);
        return 0;
    }
    return b;
}

static int store_meta(struct buf *b) {
    b->dirty = 1;
    int rc = bwrite(b);
    buf_drop(b);
    return rc ? meta_fail(rc == -1 ? -EIO : rc) : 0;
}

// 标准 CRC-32（IEEE 802.3，反射多项式 0xEDB88320），
// 与 tools/mkfs/mkfs.py 里的 zlib.crc32 一致。
static uint32_t crc32_ieee(const uint8_t *data, uint32_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (uint32_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int k = 0; k < 8; k++) {
            if (crc & 1u) crc = (crc >> 1) ^ 0xEDB88320u;
            else          crc >>= 1;
        }
    }
    return ~crc;
}

// 位图辅助宏...
#define BPB (512 * 8)
static void bitmap_set(uint32_t bno) {
    struct buf *b = hold_meta(FS_BITMAP_START + (bno / BPB));
    if (!b) return;
    journal_touch(b);
    b->data[(bno % BPB) / 8] |= (1 << (bno % 8));
    store_meta(b);
}
static void bitmap_clear(uint32_t bno) {
    struct buf *b = hold_meta(FS_BITMAP_START + (bno / BPB));
    if (!b) return;
    journal_touch(b);
    b->data[(bno % BPB) / 8] &= ~(1 << (bno % 8));
    store_meta(b);
}
static int bitmap_test(uint32_t bno) {
    struct buf *b = hold_meta(FS_BITMAP_START + (bno / BPB));
    if (!b) return meta_error;
    int used = (b->data[(bno % BPB) / 8] & (1 << (bno % 8))) != 0;
    buf_drop(b);
    return used;
}

/* V1 盘上目录包含点项。普通文件仍使用原有直接块上限。 */
enum { DIR_BLOCKS = 4, DIR_BYTES = DIR_BLOCKS * FS_BLOCK_SIZE };
_Static_assert(DIR_BYTES / sizeof(struct disk_dirent_v1) == 64, "目录必须容纳 64 槽");

static int dir_size_valid(uint32_t size) {
    return size && size <= DIR_BYTES && size % FS_BLOCK_SIZE == 0;
}

// 初始化文件系统：先校验磁盘格式，再加载根目录。
// 校验顺序：超级块 magic -> 布局参数 -> CRC32 -> 根 inode 类型 -> 根目录块内容。
// 返回 0 成功；-EINVAL 磁盘格式非法；-EIO 读盘失败。
static int check_superblock(struct buf *sb) {
    struct fs_superblock *s = (struct fs_superblock *)sb->data;
    if (s->magic != FS_MAGIC) return -EINVAL;
    if (s->block_size   != FS_BLOCK_SIZE   ||
        s->total_blocks != FS_TOTAL_BLOCKS ||
        s->inode_count  != FS_INODE_COUNT  ||
        s->inode_start  != FS_INODE_START  ||
        s->bitmap_start != FS_BITMAP_START ||
        s->data_start   != FS_DATA_START)   return -EINVAL;
    if (s->version       != FS_VERSION_V1    ||
        s->inode_blocks  != FS_INODE_BLOCKS  ||
        s->bitmap_blocks != FS_BITMAP_BLOCKS) return -EINVAL;

    // 2) CRC32：覆盖整块 512 字节，校验时最后 4 字节按 0 参与计算
    uint8_t *p = sb->data;
    uint32_t want = (uint32_t)p[FS_SB_CRC_OFFSET]
                  | ((uint32_t)p[FS_SB_CRC_OFFSET + 1] << 8)
                  | ((uint32_t)p[FS_SB_CRC_OFFSET + 2] << 16)
                  | ((uint32_t)p[FS_SB_CRC_OFFSET + 3] << 24);
    uint8_t saved[4];
    for (int i = 0; i < 4; i++) {
        saved[i] = p[FS_SB_CRC_OFFSET + i];
        p[FS_SB_CRC_OFFSET + i] = 0;
    }
    uint32_t got = crc32_ieee(p, FS_BLOCK_SIZE);
    for (int i = 0; i < 4; i++) p[FS_SB_CRC_OFFSET + i] = saved[i];
    if (got != want) return -EINVAL;

    return 0;
}

static int mount_started;

int fs_set_policy(enum fs_policy policy) {
    if (mount_started || proc_current() || journal_active()) return -EBUSY;
    if (policy != FS_LOG && policy != FS_NO_LOG) return -EINVAL;
    journal_set_direct(policy == FS_NO_LOG);
    return 0;
}

int fs_mount(void) {
    if (mount_started) return -EBUSY;
    return fs_init();
}

int fs_init(void) {
    if (proc_current() || journal_active()) return -EBUSY;
    mount_started = 1;
    meta_error = 0;
    mutex_init(&fs_lock, "fs");
    for (int i = 0; i < MAX_INODES; i++) {
        inode_table[i].valid = 0;
        inode_table[i].ref = 0;
    }
    spin_init(&table_lock, "files");
    for (int i = 0; i < FILE_COUNT; ++i) {
        file_table[i].ref = 0;
        mutex_init(&io_locks[i], "file_io");
    }
    root_inode = 0;

    // 1) 超级块：magic 与布局参数必须与 fs_disk.h 一致
    struct buf *sb = hold_meta(FS_SB_BLOCK);
    if (!sb) return meta_error;
    int checked = check_superblock(sb);
    buf_drop(sb);
    if (checked) return checked;

    int recovery = journal_replay();
    if (recovery) return recovery;

    // 3) 根目录 inode：必须是目录，size 必须整块对齐且在 1..4 块之间，
    //    且首个直接块落在数据区。
    //    size 校验不可省：dir_link 扩容时用 direct[size/512] 定位新槽位，
    //    size 为 0 或非 512 倍数会让索引错位，把新块写进 direct[0]，
    //    覆盖掉根目录首块的 "." / ".."（静默毁盘，直到下次 fs_init 才暴露）。
    root_inode = inode_by_ino(1);
    if (!root_inode) return meta_error ? meta_error : -EIO;
    if (root_inode->disk_inode.type != 2) {
        root_inode = 0;
        return -EINVAL;
    }
    uint32_t rsize = root_inode->disk_inode.size;
    if (!dir_size_valid(rsize)) {
        root_inode = 0;
        return -EINVAL;
    }
    uint32_t rblk = root_inode->disk_inode.direct[0];
    if (rblk < FS_DATA_START || rblk >= FS_TOTAL_BLOCKS) {
        root_inode = 0;
        return -EINVAL;
    }

    // 4) 根目录数据块："." 与 ".." 必须存在且指向根自身
    struct buf *rb = hold_meta(rblk);
    if (!rb) { root_inode = 0; return meta_error; }
    struct disk_dirent_v1 *de = (struct disk_dirent_v1 *)rb->data;
    if (de[0].ino != 1 || de[0].name[0] != '.' || de[0].name[1] != 0 ||
        de[1].ino != 1 || de[1].name[0] != '.' || de[1].name[1] != '.' ||
        de[1].name[2] != 0) {
        buf_drop(rb);
        root_inode = 0;
        return -EINVAL;
    }
    buf_drop(rb);
    return 0;
}

// 返回根目录的借用指针：不增加引用计数，调用者不需要也不应该 inode_put。
// 需要独立持有（如进程 cwd）时必须自行 inode_get，并在释放时 inode_put。
struct inode* fs_root(void) {
    return root_inode;
}

// 上次分配到的块号。位图仍是唯一事实来源，游标只避免每次都从数据区开头重扫
// （磁盘满测试要连续分配 32k 块，从头扫是 O(n^2)）。
static uint32_t alloc_cursor = FS_DATA_START;

/* 按位图块扫描，每次只持有一个缓存引用。范围为左闭右开。 */
static uint32_t find_free(uint32_t first, uint32_t end) {
    while (first < end) {
        struct buf *b = hold_meta(FS_BITMAP_START + first / BPB);
        if (!b) return 0;
        uint32_t stop = (first / BPB + 1) * BPB;
        if (stop > end) stop = end;
        while (first < stop &&
               (b->data[(first % BPB) / 8] & (1u << (first % 8))))
            ++first;
        buf_drop(b);
        if (first < stop) return first;
    }
    return 0;
}

static uint32_t next_free(void) {
    uint32_t bno = find_free(alloc_cursor, FS_TOTAL_BLOCKS);
    return (bno || meta_error) ? bno : find_free(FS_DATA_START, alloc_cursor);
}

uint32_t block_alloc(void) {
    uint32_t bno = next_free();
    if (bno) {
        bitmap_set(bno);
        if (meta_error) return 0;
        alloc_cursor = bno + 1;
    }
    return bno;
}

void block_free(uint32_t bno) {
    if (bno >= FS_DATA_START && bno < FS_TOTAL_BLOCKS) {
        bitmap_clear(bno);
    }
}

// 测试辅助：预视 block_alloc 下一次会分配的块号（与 block_alloc 同扫描序，
// 不修改位图与游标）。配合 buf_read_fail_block 定点注入“即将分配的新块”读失败。
uint32_t block_alloc_peek(void) {
    return next_free();
}

// 测试辅助：只读查询指定块的位图占用（1 已分配 / 0 空闲；调用者保证块号在数据区）。
int fs_bitmap_test(uint32_t bno) {
    return bitmap_test(bno);
}

// 根据 ino 读盘获取
struct inode* inode_by_ino(uint32_t ino) {
    if (ino == 0 || ino >= FS_INODE_COUNT) return 0;
    for (int i = 0; i < MAX_INODES; i++) {
        if (inode_table[i].valid && inode_table[i].ino == ino) {
            inode_get(&inode_table[i]);
            return &inode_table[i];
        }
    }
    for (int i = 0; i < MAX_INODES; i++) {
        if (!inode_table[i].valid) {
            struct inode *ip = &inode_table[i];
            uint32_t offset = ino * 64;
            uint32_t block_no = FS_INODE_START + (offset / 512);
            uint32_t in_block_offset = offset % 512;
            struct buf *b = hold_meta(block_no);
            if (!b) return 0;
            uint8_t *src = &b->data[in_block_offset];
            uint8_t *dst = (uint8_t *)&(ip->disk_inode);
            for (int j = 0; j < 64; j++) dst[j] = src[j];
            buf_drop(b);
            ip->ino = ino;
            ip->ref = 1;
            ip->valid = 1;
            return ip;
        }
    }
    return 0;   // 32 个槽位全部被引用中。有了 inode_put 的回收机制后，
                // 只有真的同时打开 32 个 inode 才会到这里；交给调用者处理
}
uint32_t inode_alloc(void) {
    // 直接扫 inode 区磁盘块，不占用缓存槽
    // 注意：仅当目标 inode 没有被别人缓存在内存且带未写回修改时才安全；
    // create 的调用场景（新分配的 inode 无人持有）满足该前提。
    for (uint32_t b = 0; b < (FS_INODE_COUNT * 64 + 511) / 512; b++) {
        struct buf *bp = hold_meta(FS_INODE_START + b);
        if (!bp) return 0;
        for (uint32_t k = 0; k < 512 / 64; k++) {
            uint32_t ino = b * (512 / 64) + k;
            struct dinode_v1 *dip = (struct dinode_v1 *)(bp->data + k * 64);
            if (ino == 0 || dip->type != 0) continue;
            // 已删除的 inode 可能仍有临时查找引用，释放前不得复用其编号。
            int held = 0;
            for (int i = 0; i < MAX_INODES; ++i)
                if (inode_table[i].valid && inode_table[i].ino == ino) held = 1;
            if (held) continue;
            journal_touch(bp);
            dip->type = 1;            // 默认普通文件，create 会再覆盖为目标 type
            dip->nlink = 1;
            dip->size = 0;
            for (int i = 0; i < 8; i++) dip->direct[i] = 0;
            dip->indirect = 0;
            return store_meta(bp) ? 0 : ino;
        }
        buf_drop(bp);
    }
    return 0;   // inode 耗尽
}
// 把指定 ino 在磁盘上标记为空闲（绕过缓存槽直接写盘）。
// 仅用于"刚被 inode_alloc 标记、但 inode_by_ino 抢缓存槽失败"的回滚：
// 此时没有任何槽持有该 inode，直接写盘与正常 iupdate 等价。
static void inode_release(uint32_t ino) {
    if (ino == 0 || ino >= FS_INODE_COUNT) return;
    uint32_t offset = ino * 64;
    struct buf *b = hold_meta(FS_INODE_START + offset / 512);
    if (!b) return;
    struct dinode_v1 *dip = (struct dinode_v1 *)(b->data + offset % 512);
    journal_touch(b);
    dip->type = 0;
    dip->nlink = 0;
    dip->size = 0;
    for (int i = 0; i < 8; i++) dip->direct[i] = 0;
    dip->indirect = 0;
    store_meta(b);
}
void inode_get(struct inode *ip) {
    if (ip) {
        if (ip->ref == INT32_MAX) panic("inode 引用溢出");
        ++ip->ref;
    }
}
void inode_put(struct inode *ip) {
    if (!ip || ip->ref <= 0) return;
    /* 根的永久引用只由挂载层持有，借用者不能将其释放。 */
    if (ip == root_inode && ip->ref == 1) return;
    ip->ref--;
    /* 修改点已经在事务内执行 iupdate。最后一次 put 仅回收缓存槽，
     * 避免只读查询、关闭和进程回收绕过日志直接写 home。 */
    if (ip->ref == 0) ip->valid = 0;
}
// File 管理
struct file* file_alloc(void) {
    struct file *f = 0;
    spin_lock(&table_lock);
    for (int i = 0; i < FILE_COUNT; ++i) {
        if (file_table[i].ref) continue;
        f = &file_table[i];
        *f = (struct file){ .ref = 1 };
        pipes[i] = 0;
        break;
    }
    spin_unlock(&table_lock);
    return f;
}

void file_get(struct file *f) {
    if (!f) return;
    spin_lock(&table_lock);
    if (f->ref <= 0 || f->ref == INT32_MAX) panic("文件引用异常");
    ++f->ref;
    spin_unlock(&table_lock);
}

void file_put(struct file *f) {
    if (!f) return;
    spin_lock(&table_lock);
    if (f->ref <= 0) panic("重复释放文件");
    if (--f->ref) { spin_unlock(&table_lock); return; }
    /* 复用槽前保存后端，释放期间不持表锁。 */
    struct inode *ip = f->ip;
    struct pipe *p = pipes[f - file_table];
    bool writer = f->writable;
    f->ip = 0;
    spin_unlock(&table_lock);
    if (p) pipe_end_close(p, writer);
    if (ip) {
        fs_enter();
        inode_put(ip);
        fs_leave();
    }
}

int file_new_pipe(struct pipe *p, bool writer, struct file **out) {
    if (!out) return -EINVAL;
    *out = 0;
    if (!p) return -EINVAL;
    struct file *f = file_alloc();
    if (!f) return -ENFILE;
    pipes[f - file_table] = p;
    f->type = FILE_TYPE_PIPE;
    f->readable = !writer;
    f->writable = writer;
    *out = f;
    return 0;
}

// ---------------- 目录操作 ----------------
// 在目录 dp 中寻找名字为 name 的项，返回对应的 ino
static uint32_t dir_lookup(struct inode *dp, char *name, uint32_t *offset_out) {
    if (dp->disk_inode.type != 2 || !dir_size_valid(dp->disk_inode.size)) return 0;
    struct buf *b;
    struct disk_dirent_v1 *de;

    for (uint32_t off = 0; off < dp->disk_inode.size; off += sizeof(struct disk_dirent_v1)) {
        uint32_t bno = dp->disk_inode.direct[off / 512];
        if (bno == 0) continue; // 空块
        b = hold_meta(bno);
        if (!b) return 0;
        de = (struct disk_dirent_v1 *)(b->data + (off % 512));
        if (de->ino != 0 && strncmp(de->name, name, 28) == 0) {
            if (offset_out) *offset_out = off;
            uint32_t found = de->ino;
            buf_drop(b);
            return found;
        }
        buf_drop(b);
    }
    return 0;
}

// 在目录 dp 中写入一条记录
int dir_link(struct inode *dp, char *name, uint32_t ino) {
    if (dp->disk_inode.type != 2) return -ENOTDIR;

    // 先检查边界，再扫描可复用的空槽。禁止分配第五块。
    uint32_t dsize = dp->disk_inode.size;
    if (!dir_size_valid(dsize)) return -EINVAL;

    struct buf *b;
    struct disk_dirent_v1 *de;

    // 1) 先在现有目录块里找空槽位（ino == 0 的 dirent）
    for (uint32_t off = 0; off < dsize; off += sizeof(struct disk_dirent_v1)) {
        uint32_t bno = dp->disk_inode.direct[off / 512];
        if (bno == 0) continue;
        b = hold_meta(bno);
        if (!b) return meta_error;
        de = (struct disk_dirent_v1 *)(b->data + (off % 512));
        if (de->ino == 0) {
            journal_touch(b);
            de->ino = ino;
            strncpy(de->name, name, 28);
            return store_meta(b);
        }
        buf_drop(b);
    }

    // 2) 没有空槽 → 扩容到新块（size 已保证对齐，索引必落在 0..7）
    if (dsize == DIR_BYTES) return -ENOSPC;

    uint32_t new_bno = block_alloc();
    if (new_bno == 0) return -ENOSPC;  // 分配失败：此时还没修改任何状态，调用方可安全回滚

    b = hold_meta(new_bno);
    if (!b) return meta_error;
    journal_touch(b);
    for (int i = 0; i < 512; i++) b->data[i] = 0;   // 清空新块
    de = (struct disk_dirent_v1 *)b->data;
    de->ino = ino;
    strncpy(de->name, name, 28);
    if (store_meta(b)) return meta_error;

    // 3) 更新父目录 inode 并立即持久化——这是 A 指出的丢失点：
    //    以前只改了内存里的 direct[]/size，重启后目录扩容整个消失。
    dp->disk_inode.direct[dsize / FS_BLOCK_SIZE] = new_bno;
    dp->disk_inode.size = dsize + FS_BLOCK_SIZE;
    iupdate(dp);
    return 0;
}
// 成功：返回目标 inode（ref +1，调用者须 put）；
//      若 iparent 非空，同时返回父目录（ref +1，调用者须 put）。
// 失败：返回 0，且 *iparent 置 0（不返回任何需要调用者管理的引用）。
// 支持绝对路径（"/a/b"）与相对 start 的路径；"."、".." 按目录语义解析。
// start 为 0 时按根目录解析（namei 即此语义）。
static struct inode* namei_at_locked(struct inode *start, char *path,
                       struct inode **iparent, char *name) {
    struct inode *dp = path_parent(start, path, name, 0);   // 返回持有引用的父目录
    if (!dp) {
        if (iparent) *iparent = 0;
        return 0;
    }
    uint32_t ino = dir_lookup(dp, name, 0);
    if (ino == 0) {
        inode_put(dp);
        if (iparent) *iparent = 0;            // 查不到时不交付父目录引用，防误 put
        return 0;
    }

    struct inode *ip = inode_by_ino(ino);     // ref +1
    if (ip && iparent) *iparent = dp;         // 父目录引用转交调用者
    else inode_put(dp);
    if (!ip && iparent) *iparent = 0;
    return ip;
}

struct inode* namei(char *path, struct inode **iparent, char *name) {
    return namei_at(0, path, iparent, name);
}
// ---------------- 文件创建 create ----------------
static struct inode* create_locked(struct inode *cwd, char *path, uint16_t type) {
    char name[28];
    struct inode *dp = path_parent(cwd, path, name, 0);   // 父目录，持有引用
    if (!dp) return 0;                               // 非法路径 / 中间目录不存在

    if (dir_lookup(dp, name, 0) != 0) {              // 已存在
        inode_put(dp);
        return 0;
    }

    uint32_t ino = inode_alloc();
    if (ino == 0) {                                  // inode 耗尽
        inode_put(dp);
        return 0;
    }

    struct inode *ip = inode_by_ino(ino);            // 到手 ref == 1
    if (!ip) {
        inode_release(ino);                          // 缓存槽满：回滚磁盘 inode，避免永久泄漏
        inode_put(dp);
        return 0;
    }
    ip->disk_inode.type = type;
    ip->disk_inode.nlink = 1;
    ip->disk_inode.size = 0;
    for (int i = 0; i < 8; i++) ip->disk_inode.direct[i] = 0;
    ip->disk_inode.indirect = 0;
    iupdate(ip);                                     // 持久化新 inode

    int r = dir_link(dp, name, ino);
    if (r != 0) {
        // 失败回滚：把刚占用的 inode 标记为空闲并写回，下次 inode_alloc 可再分配。
        // 注意 dir_link 在 block_alloc 失败时不改任何状态，所以这里不需要回滚目录。
        ip->disk_inode.type = 0;
        ip->disk_inode.nlink = 0;
        iupdate(ip);
        inode_put(ip);                               // ref 归零，槽位回收
        inode_put(dp);
        return 0;
    }

    inode_put(dp);    // 父目录引用用完即还
    return ip;    // 引用所有权：调用者 put 一次即完全释放，不再需要额外 inode_get
}
// ---------------- 目录的创建与删除 ----------------
// 创建目录：分配目录 inode -> 分配首块并预置 "." / ".." -> 链入父目录。
// 任意一步失败都回滚已分配的资源（inode / 数据块），不留半成品。
static int fs_mkdir_locked(struct inode *cwd, char *path) {
    char name[28];
    struct inode *dp;
    struct inode *ip;
    struct buf *b;
    struct disk_dirent_v1 *de;
    uint32_t ino, bno;
    int r;

    // mkdir 目标本就是目录，末尾 '/' 合法：末分量尚不存在也允许通过（1）
    dp = path_parent(cwd, path, name, 1);      // 父目录，持有引用
    if (!dp) return -EINVAL;
    // "." / ".." 是目录内部条目，不允许作为新建名
    if (name[0] == '.' && (name[1] == 0 || (name[1] == '.' && name[2] == 0))) {
        inode_put(dp);
        return -EINVAL;
    }

    if (dir_lookup(dp, name, 0) != 0) {      // 已存在
        inode_put(dp);
        return -EEXIST;
    }

    ino = inode_alloc();
    if (ino == 0) {                          // inode 耗尽
        inode_put(dp);
        return -ENOSPC;
    }

    ip = inode_by_ino(ino);                  // 到手 ref == 1
    if (!ip) {
        inode_release(ino);                  // 缓存槽满：回滚磁盘 inode
        inode_put(dp);
        return -ENOSPC;
    }
    ip->disk_inode.type = 2;
    ip->disk_inode.nlink = 1;
    ip->disk_inode.size = 0;
    for (int i = 0; i < 8; i++) ip->disk_inode.direct[i] = 0;
    ip->disk_inode.indirect = 0;

    // 首块：slot0="." slot1=".."，其余清零。size 记 512（占满整块），
    // 与 mkfs 根目录、dir_link 扩容保持同一约定，扩容索引才不会错位。
    bno = block_alloc();
    if (bno == 0) {
        ip->disk_inode.type = 0;             // 回滚：归还 inode
        ip->disk_inode.nlink = 0;
        iupdate(ip);
        inode_put(ip);
        inode_put(dp);
        return -ENOSPC;
    }
    b = hold_meta(bno);
    if (!b) { inode_put(ip); inode_put(dp); return meta_error; }
    journal_touch(b);
    for (int i = 0; i < 512; i++) b->data[i] = 0;
    de = (struct disk_dirent_v1 *)b->data;
    de[0].ino = ino;
    strncpy(de[0].name, ".", 28);
    de[1].ino = dp->ino;                     // ".." 指向真实父目录（可能是非根目录）
    strncpy(de[1].name, "..", 28);
    if (store_meta(b)) { inode_put(ip); inode_put(dp); return meta_error; }

    ip->disk_inode.direct[0] = bno;
    ip->disk_inode.size = 512;
    iupdate(ip);

    r = dir_link(dp, name, ino);
    if (r != 0) {
        block_free(bno);                     // 回滚：归还首块
        ip->disk_inode.type = 0;
        ip->disk_inode.nlink = 0;
        ip->disk_inode.size = 0;
        ip->disk_inode.direct[0] = 0;
        iupdate(ip);
        inode_put(ip);
        inode_put(dp);
        return r;
    }

    inode_put(ip);                           // 成功：调用方不持有引用
    inode_put(dp);
    return 0;
}

/* 释放最多修改八个位图块及 inode，索引本身不必改写。 */
static int valid_data_block(uint32_t block) {
    return block >= FS_DATA_START && block < FS_TOTAL_BLOCKS;
}

/* 在文件系统锁内收集本 inode 的全部块号，校验完才回收。
 * 不持有索引块访问位图，避免嵌套获取缓存锁。跨 inode 归属由 fsck 检查。 */
static int truncate_locked(struct inode *ip) {
    struct dinode_v1 *d = &ip->disk_inode;
    uint32_t blocks[8 + 1 + 128];
    unsigned count = 0;
    for (unsigned i = 0; i < 8; ++i)
        if (d->direct[i]) blocks[count++] = d->direct[i];
    if (d->indirect) {
        if (d->type != FILE_TYPE_REG || !valid_data_block(d->indirect))
            return -ECORRUPT;
        blocks[count++] = d->indirect;
        struct buf *b;
        int rc = buf_hold(d->indirect, &b);
        if (rc) return rc;
        const uint32_t *entries = (const uint32_t *)b->data;
        for (unsigned j = 0; j < 128; ++j)
            if (entries[j]) blocks[count++] = entries[j];
        buf_drop(b);
    }
    for (unsigned i = 0; i < count; ++i) {
        if (!valid_data_block(blocks[i])) return -ECORRUPT;
        for (unsigned j = 0; j < i; ++j)
            if (blocks[i] == blocks[j]) return -ECORRUPT;
        int used = bitmap_test(blocks[i]);
        if (used < 0) return used;
        if (!used) return -ECORRUPT;
    }
    for (unsigned i = 0; i < count; ++i) {
        block_free(blocks[i]);
        if (meta_error) return meta_error;
    }
    for (unsigned i = 0; i < 8; ++i) d->direct[i] = 0;
    d->indirect = 0;
    d->size = 0;
    return 0;
}

// 删除文件或空目录。
// 顺序刻意：先清 dirent（名字立即消失）-> 回收数据块 -> 重置 inode。
// 中途崩溃只"泄漏"块，绝不留指向已释放 inode 的悬空目录项。
static int fs_unlink_locked(struct inode *cwd, char *path, int regular_only) {
    char name[28];
    struct inode *dp = 0;
    struct inode *ip;
    struct buf *b;
    struct disk_dirent_v1 *de;
    uint32_t off, i, j;
    int r = 0;

    dp = path_parent(cwd, path, name, 0);      // 父目录，持有引用
    if (!dp) return -EINVAL;
    if (name[0] == '.' && (name[1] == 0 || (name[1] == '.' && name[2] == 0))) {
        inode_put(dp);
        return -EINVAL;                      // 不允许删 "." / ".."
    }

    uint32_t tino = dir_lookup(dp, name, 0);
    if (tino == 0) {
        inode_put(dp);
        return -ENOENT;
    }
    ip = inode_by_ino(tino);                 // ref +1
    if (!ip) {
        inode_put(dp);
        return -ENOENT;
    }

    if (regular_only && fs_isdir(ip)) { r = -EISDIR; goto out; }
    // 根目录保护（先判，比 EBUSY 更准确）
    if (ip->ino == 1) {
        r = -EPERM;
        goto out;
    }

    /* 新入口只计算活动文件对象和执行引用。旧入口仍保护裸 inode 借用者。
     * fs_lock 持有期间不会发布新的 inode 文件，表锁只覆盖短扫描。 */
    int busy = exec_refs[ip->ino] != 0;
    spin_lock(&table_lock);
    for (int slot = 0; slot < FILE_COUNT && !busy; ++slot)
        busy = file_table[slot].ref && file_table[slot].ip == ip;
    spin_unlock(&table_lock);
    if (busy || (!regular_only && ip->ref > 1)) {
        r = -EBUSY;
        goto out;
    }

    // 目录为空的判定：检查全部有效目录块（首块跳过 "." / ".."）。
    // 不能只扫 direct[0]：dir_link 支持目录扩容到 direct[1..3]，
    // 只扫首块会把"首块已空、扩容块仍有项"的目录误判为空。
    if (ip->disk_inode.type == 2) {
        if (!dir_size_valid(ip->disk_inode.size)) {
            r = -EINVAL;
            goto out;
        }
        for (i = 0; i < 8; i++) {
            if (i >= DIR_BLOCKS && ip->disk_inode.direct[i]) {
                r = -EINVAL;
                goto out;
            }
            if (ip->disk_inode.direct[i] == 0) continue;
            b = hold_meta(ip->disk_inode.direct[i]);
            if (!b) { r = meta_error; goto out; }
            de = (struct disk_dirent_v1 *)b->data;
            for (j = (i == 0) ? 2 : 0; j < 512 / sizeof(struct disk_dirent_v1); j++) {
                if (de[j].ino != 0) {
                    buf_drop(b);
                    r = -ENOTEMPTY;
                    goto out;
                }
            }
            buf_drop(b);
        }
    }

    // 1) 清除父目录中的 dirent
    if (dir_lookup(dp, name, &off) == 0) {
        r = -ENOENT;                         // 理论不可达：namei 刚刚找到
        goto out;
    }
    b = hold_meta(dp->disk_inode.direct[off / 512]);
    if (!b) { r = meta_error; goto out; }
    de = (struct disk_dirent_v1 *)(b->data + (off % 512));
    journal_touch(b);
    for (uint32_t k = 0; k < sizeof(*de); k++) ((uint8_t *)de)[k] = 0;
    r = store_meta(b);
    if (r) goto out;

    r = truncate_locked(ip);
    if (r) goto out;

    // 3) 重置 inode 为空闲，代际号 +1 标记一次回收
    ip->disk_inode.type = 0;
    ip->disk_inode.nlink = 0;
    ip->disk_inode.size = 0;
    for (i = 0; i < 8; i++) ip->disk_inode.direct[i] = 0;
    ip->disk_inode.indirect = 0;
    ip->disk_inode.generation++;
    iupdate(ip);

out:
    inode_put(ip);
    if (dp) inode_put(dp);
    return r;
}
// 辅助函数：根据 inode 和逻辑块号，找到真实的物理块号
// 逻辑块号：文件内的第几个 512 字节块 (从 0 开始)
/* V1 一级索引含 128 个小端块号。缺失条目和读盘错误分别处理。 */
static int bmap(struct inode *ip, uint32_t bn, uint32_t *out) {
    if (bn >= 136) return -EFBIG;
    if (bn < 8) *out = ip->disk_inode.direct[bn];
    else if (!ip->disk_inode.indirect) *out = 0;
    else {
        struct buf *b;
        if (!valid_data_block(ip->disk_inode.indirect)) return -ECORRUPT;
        int rc = buf_hold(ip->disk_inode.indirect, &b);
        if (rc) return rc;
        *out = ((uint32_t *)b->data)[bn - 8];
        buf_drop(b);
    }
    if (*out && (!valid_data_block(*out) || *out == ip->disk_inode.indirect)) return -ECORRUPT;
    return 0;
}

static int install_block(struct inode *ip, uint32_t bn, uint32_t bno) {
    if (bn < 8) { ip->disk_inode.direct[bn] = bno; return 0; }
    uint32_t index = ip->disk_inode.indirect;
    int fresh = !index;
    if (fresh && !(index = block_alloc())) return -ENOSPC;
    struct buf *b;
    int rc = buf_hold(index, &b);
    if (rc) { if (fresh) block_free(index); return rc; }
    journal_touch(b);
    uint32_t *entries = (uint32_t *)b->data;
    if (fresh) for (int i = 0; i < 128; ++i) entries[i] = 0;
    entries[bn - 8] = bno;
    rc = store_meta(b);
    if (rc) return rc;
    ip->disk_inode.indirect = index;
    return 0;
}

// 读取文件。返回实际读取字节数；0 表示已到文件末尾；
// 负值表示错误（-EINVAL 参数非法，-EIO 读盘失败）。
static int fs_read_locked(struct inode *ip, uint64_t offset, void *dst, uint32_t n) {
    if (!ip || !dst) return -EINVAL;             // 空指针
    if (n == 0) return 0;
    if (offset >= ip->disk_inode.size) return 0;  // 读越界视为 EOF
    if (n > ip->disk_inode.size - offset) {
        n = (uint32_t)(ip->disk_inode.size - offset); // 截断到文件末尾
    }

    uint32_t total = 0;
    uint8_t *buf = (uint8_t *)dst;

    while (total < n) {
        uint32_t bn = (uint32_t)(offset / 512);       // 逻辑块号
        uint32_t off_in_block = (uint32_t)(offset % 512); // 块内偏移
        uint32_t to_read = 512 - off_in_block;        // 这一块还能读多少
        if (to_read > n - total) to_read = n - total;

        uint32_t bno;
        int mapped = bmap(ip, bn, &bno);
        if (mapped) return total ? (int)total : mapped;
        if (bno == 0) {
            // 旧低层接口保留直接块空洞兼容，间接区缺块不得伪造 ELF 内容。
            if (bn >= 8) return -ECORRUPT;
            for (uint32_t i = 0; i < to_read; i++) buf[total + i] = 0;
        } else {
            struct buf *b;
            int rc = buf_hold(bno, &b);
            if (rc) return total > 0 ? (int)total : rc;
            uint8_t *src = &b->data[off_in_block];
            for (uint32_t i = 0; i < to_read; i++) buf[total + i] = src[i];
            buf_drop(b);
        }

        total += to_read;
        offset += to_read;
    }
    return (int)total;
}

// 写入文件。返回实际写入字节数；0 < r < n 表示中途磁盘满；
// 负值表示错误（-EINVAL 参数非法，-EIO 读盘失败，-EFBIG 超出 68 KiB 上限）。
static int fs_write_locked(struct inode *ip, uint64_t offset, void *src, uint32_t n) {
    if (!ip || !src) return -EINVAL;                 // 空指针
    if (n == 0) return 0;
    // 边界用减法写法，避免 offset + n 在 uint64 上回绕
    if (offset > FS_MAX_BYTES) return -EFBIG;
    if (n > (uint32_t)(FS_MAX_BYTES - offset)) return -EFBIG;

    uint32_t total = 0;
    uint8_t *buf = (uint8_t *)src;
    int ip_dirty = 0;        // direct[] 或 size 有变动，循环结束后统一 iupdate
    int io_err = 0;          // 首块失败返回错误，部分成功则只报告已写字节

    while (total < n) {
        uint32_t bn = (uint32_t)(offset / 512);
        uint32_t off_in_block = (uint32_t)(offset % 512);
        uint32_t to_write = 512 - off_in_block;
        if (to_write > n - total) to_write = n - total;

        uint32_t bno;
        io_err = bmap(ip, bn, &bno);
        if (io_err) break;
        int just_alloc = 0;
        struct buf *b;

        if (bno == 0) {
            bno = block_alloc();
            if (bno == 0) {
                io_err = -ENOSPC;
                break;
            }

            just_alloc = 1;
        }
        int rc = buf_hold(bno, &b);
        if (rc) {
            if (just_alloc) block_free(bno);
            io_err = rc;
            break;
        }
        if (just_alloc) {
            io_err = install_block(ip, bn, bno);
            if (io_err) {
                buf_drop(b);
                block_free(bno);
                break;
            }
            ip_dirty = 1;
        }
        journal_touch(b);
        if (just_alloc)
            for (int i = 0; i < 512; i++) b->data[i] = 0;
        uint8_t *dst = &b->data[off_in_block];
        for (uint32_t i = 0; i < to_write; i++) dst[i] = buf[total + i];
        b->dirty = 1;
        int written = bwrite(b);
        buf_drop(b);
        if (written) return meta_fail(-EIO);

        total += to_write;
        offset += to_write;

        if (offset > ip->disk_inode.size) {
            ip->disk_inode.size = (uint32_t)offset;
            ip_dirty = 1;
        }
    }

    // 只要 inode 有变动就必须落盘：否则新分配的 direct[] 只留在内存，而块
    // 位图已标记占用，造成块泄漏；此前成功写入的部分也会因 size 未更新而
    // 对后续读端不可见。
    if (ip_dirty) iupdate(ip);
    if (io_err) return total > 0 ? (int)total : io_err;
    return (int)total;
}

// ---------------- 文件对象接口（供 B 的 FD 层与 exec 使用） ----------------
// file_alloc 得到的是空对象（ip=0）；这组接口补齐
// "路径 -> 打开的文件 -> 带位移读写 -> 关闭回收" 的完整生命周期。
#ifndef B_FS_V1
static struct file* fs_open_locked(char *path, int writable) {
    char name[28];
    struct inode *ip = namei_at_locked(0, path, 0, name);
    if (!ip) return 0;
    if (ip->disk_inode.type != 1) {      // 只开普通文件，目录走目录接口
        inode_put(ip);
        return 0;
    }
    struct file *f = file_alloc();
    if (!f) { inode_put(ip); return 0; }
    f->ip = ip;                          // namei 带回的 ref 转交给 file 对象
    f->type = FILE_TYPE_REG;
    f->offset = 0;
    f->readable = 1;
    f->writable = writable ? 1 : 0;
    return f;
}
#endif

void fs_close(struct file *f) {
    file_put(f);                         // ref->0 时自动 inode_put(f->ip)
}

static int fs_fread_locked(struct file *f, void *dst, uint32_t n) {
    if (!f || !f->readable) return -EBADF;
    int r = fs_read_locked(f->ip, f->offset, dst, n);
    if (r > 0) f->offset += (uint32_t)r;
    return r;
}

static int fs_fwrite_locked(struct file *f, void *src, uint32_t n) {
    if (!f || !f->writable) return -EBADF;
    if (n && f->offset > f->ip->disk_inode.size) return -EINVAL;
    int r = write_tx_locked(f->ip, f->offset, src, n);
    if (r > 0) f->offset += (uint32_t)r;
    return r;
}

#ifndef B_FS_V1
int fs_pread(struct file *f, uint64_t offset, void *dst, uint32_t n) {
    if (!f || !f->readable) return -EBADF;
    if (f->type == FILE_TYPE_DIR) return -EISDIR;
    return fs_read(f->ip, offset, dst, n);   // 不推进 f->offset
}
#endif

int fs_isdir(struct inode *ip) {
    return ip && ip->disk_inode.type == 2;
}

// 回调风格目录遍历。跳过 "." / ".." 和空槽（ino==0）。
static int fs_dir_foreach_locked(struct inode *dp,
                   int (*cb)(const char *name, uint32_t ino, void *ctx),
                   void *ctx) {
    if (!dp || dp->disk_inode.type != 2) return -ENOTDIR;
    if (!cb || !dir_size_valid(dp->disk_inode.size)) return -EINVAL;

    struct buf *b;
    struct disk_dirent_v1 *de;

    for (uint32_t off = 0; off < dp->disk_inode.size; off += sizeof(struct disk_dirent_v1)) {
        uint32_t bno = dp->disk_inode.direct[off / 512];
        if (bno == 0) continue;   // 该块未分配
        b = hold_meta(bno);
        if (!b) return meta_error;
        struct disk_dirent_v1 entry = *(struct disk_dirent_v1 *)(b->data + (off % 512));
        buf_drop(b);
        de = &entry;
        if (de->ino == 0) continue;   // 空槽
        // 跳过 "." 和 ".."
        if (de->name[0] == '.' && (de->name[1] == '\0' || (de->name[1] == '.' && de->name[2] == '\0')))
            continue;
        int rc = cb(de->name, de->ino, ctx);
        if (rc != 0) return rc;   // 回调要求提前终止
    }
    return 0;
}
// 把内存 inode 的 disk_inode（64B）写回磁盘 inode 区
// 提取自 inode_alloc/create/fs_write 中重复出现的三段相同的写回逻辑
static void iupdate(struct inode *ip) {
    uint32_t offset = ip->ino * 64;
    uint32_t bno = FS_INODE_START + (offset / 512);
    struct buf *b = hold_meta(bno);
    if (!b) return;
    journal_touch(b);
    uint8_t *dst = &b->data[offset % 512];
    uint8_t *src = (uint8_t *)&(ip->disk_inode);
    for (int j = 0; j < 64; j++) dst[j] = src[j];
    store_meta(b);
}

// 解析 path 的父目录，把最后一个分量写入 name（调用者缓冲区至少 28 字节）。
// start 为 0 或以 '/' 开头时从根开始；否则从 start 开始（供 cwd 相对路径使用）。
// 支持 "." 与 ".."（根目录的 ".." 仍为根），支持连续的 '/'。
// 末尾 '/' 契约（路径以 '/' 结尾且不是根 "/" 本身）：最后一个分量被显式
// 声明为目录，必须已存在且确实是目录，否则整个查找失败——否则
// open/create/unlink "/test.txt/" 会被剥掉斜杠后静默作用到普通文件。
// 唯一例外：last_may_be_missing=1（仅 mkdir）。mkdir 目标本就是目录，
// 末尾 '/' 是合法写法，末分量尚不存在时仍返回父目录，交由 mkdir 创建。
// 成功返回持有引用（ref +1）的父目录 inode，调用者必须 inode_put；
// 失败返回 0，且不留下任何需要调用者释放的引用（失败路径无任何状态改动）。
static struct inode* path_parent(struct inode *start, char *path, char *name,
                                 int last_may_be_missing) {
    if (!path || !name) return 0;

    struct inode *cur;
    if (path[0] == '/') cur = fs_root();
    else cur = start ? start : fs_root();
    if (!cur) return 0;
    inode_get(cur);                      // 统一持有一份引用，便于逐级 inode_put

    // 末尾 '/' 检测：长度大于 1 且最后一个字符是 '/'（根 "/" 本身不算）
    int trail = 0;
    {
        char *e = path;
        while (*e) e++;
        if (e > path + 1 && e[-1] == '/') trail = 1;
    }

    char *p = path;
    while (*p == '/') p++;               // 跳过前导 '/'
    if (*p == 0) { inode_put(cur); return 0; }   // 空路径（"" 或 "/"）

    for (;;) {
        char comp[28];
        int i = 0;
        while (p[i] && p[i] != '/') {
            if (i >= 27) { inode_put(cur); return 0; }   // 单份量超过 27 字符
            comp[i] = p[i];
            i++;
        }
        comp[i] = 0;

        char *rest = p + i;
        while (*rest == '/') rest++;
        if (i == 0) { inode_put(cur); return 0; }

        if (cur->disk_inode.type != 2) { inode_put(cur); return 0; }  // 中间分量不是目录

        if (*rest == 0) {                // 最后一个分量：cur 即父目录
            if (trail && !last_may_be_missing) {
                // 末尾 '/'：末分量必须存在且为目录，否则查找失败（未改任何状态）
                uint32_t tino = dir_lookup(cur, comp, 0);
                struct inode *ti = tino ? inode_by_ino(tino) : 0;
                int ok = (ti != 0) && (ti->disk_inode.type == 2);
                if (ti) inode_put(ti);
                if (!ok) { inode_put(cur); return 0; }
            }
            for (int k = 0; k <= i; k++) name[k] = comp[k];
            return cur;
        }

        uint32_t nino;
        if (comp[0] == '.' && comp[1] == 0) {
            nino = cur->ino;             // "." 指向自身
        } else if (comp[0] == '.' && comp[1] == '.' && comp[2] == 0) {
            nino = 1;                    // 兜底：根目录的 ".." 是自身
            if (cur->disk_inode.direct[0] != 0) {
                struct buf *b = hold_meta(cur->disk_inode.direct[0]);
                if (!b) { inode_put(cur); return 0; }
                struct disk_dirent_v1 *de = (struct disk_dirent_v1 *)b->data;
                if (de[1].ino != 0 && de[1].name[0] == '.' && de[1].name[1] == '.')
                    nino = de[1].ino;
                buf_drop(b);
            }
        } else {
            nino = dir_lookup(cur, comp, 0);
            if (nino == 0) { inode_put(cur); return 0; }
        }

        struct inode *next = inode_by_ino(nino);
        if (!next) { inode_put(cur); return 0; }
        inode_put(cur);                  // 释放上一级
        cur = next;
        p = rest;
    }
}

/* 旧接口的事务边界。固定容量的内存快照不依赖分配器。 */
static struct inode saved_inodes[MAX_INODES];
static uint32_t saved_cursor;

static void copy_inodes(struct inode *to, const struct inode *from) {
    volatile uint8_t *dst = (volatile uint8_t *)to;
    const uint8_t *src = (const uint8_t *)from;
    for (unsigned i = 0; i < sizeof(inode_table); i++) dst[i] = src[i];
}

static int start_change(void) {
#if defined(B_FS_V1) && defined(B_WORKLOAD)
    /* B 的固定单进程工作负载在系统调用分发期间提供操作号。 */
    extern uint64_t b_active_op(void);
    uint64_t op = b_active_op();
    if (!op) return -EINVAL;
    int rc = journal_begin(op);
#elif defined(FS_OP_VERIFY)
    extern uint64_t fs_verify_op_id(void);
    int rc = journal_begin(fs_verify_op_id());
#else
    int rc = journal_begin(0);
#endif
    if (rc) return rc;
    copy_inodes(saved_inodes, inode_table);
    saved_cursor = alloc_cursor;
    return 0;
}

static int finish_change(int result) {
#ifdef FS_LOCK_VERIFY
    extern void fs_verify_before_commit(void);
    fs_verify_before_commit();
#endif
    if (meta_error) result = meta_error;
    int rc = result < 0 ? result : journal_commit();
    if (!rc) return result;
    copy_inodes(inode_table, saved_inodes);
    alloc_cursor = saved_cursor;
    journal_abort(rc);
    return rc;
}

static struct inode *create_tx_locked(char *path, uint16_t type) {
    if (start_change()) return 0;
    struct inode *ip = create_locked(0, path, type);
    return finish_change(ip ? 0 : -EINVAL) ? 0 : ip;
}

#ifndef B_FS_V1
int fs_mkdir(char *path) {
    fs_enter();
    int rc = start_change();
    if (!rc) rc = finish_change(fs_mkdir_locked(0, path));
    fs_leave();
    return rc;
}
#endif

#ifndef B_FS_V1
int fs_unlink(char *path) {
    fs_enter();
    int rc = start_change();
    if (!rc) rc = finish_change(fs_unlink_locked(0, path, 0));
    fs_leave();
    return rc;
}
#endif

static int write_tx_locked(struct inode *ip, uint64_t offset, void *src, uint32_t n) {
    if (!ip || !src) return -EINVAL;
    if (!n) return 0;
    if (!ip->valid || !ip->disk_inode.type) return -ENOENT;
    if (fs_isdir(ip)) return -EISDIR;
    if (exec_refs[ip->ino]) return -EBUSY;
    if (offset > FS_MAX_BYTES || n > FS_MAX_BYTES - offset) return -EFBIG;
    uint32_t done = 0;
    while (done < n) {
        uint32_t part = 4 * FS_BLOCK_SIZE - (offset + done) % FS_BLOCK_SIZE;
        if (part > n - done) part = n - done;
        int rc = start_change();
        if (!rc)
            rc = finish_change(fs_write_locked(ip, offset + done, (uint8_t *)src + done, part));
        if (rc <= 0) return done ? (int)done : rc;
        logical_bytes += rc;
        done += rc;
        if ((uint32_t)rc < part) break;
    }
    return (int)done;
}

struct inode* namei_at(struct inode *start, char *path,
                       struct inode **iparent, char *name) {
    fs_enter();
    struct inode* result = namei_at_locked(start, path, iparent, name);
    fs_leave();
    return result;
}

int fs_read(struct inode *ip, uint64_t offset, void *dst, uint32_t n) {
    fs_enter();
    int result = fs_read_locked(ip, offset, dst, n);
    fs_leave();
    return result;
}

#ifndef B_FS_V1
struct file* fs_open(char *path, int writable) {
    fs_enter();
    struct file* result = fs_open_locked(path, writable);
    fs_leave();
    return result;
}
#endif

struct file* fs_open_create(char *path, int writable) {
    struct file *f;
    if (fs_open_flags(0, path, O_CREATE | (writable ? O_RDWR : O_RDONLY), &f))
        return 0;
    if (f->type == FILE_TYPE_REG) return f;
    file_put(f);
    return 0;
}

int fs_fread(struct file *f, void *dst, uint32_t n) {
    if (!f) return -EBADF;
    if (f->type == FILE_TYPE_DIR) return -EISDIR;
    if (f->type != FILE_TYPE_REG) return -EBADF;
    struct mutex *lock = &io_locks[f-file_table];
    mutex_lock(lock);
    fs_enter();
    int result = fs_fread_locked(f, dst, n);
    fs_leave();
    mutex_unlock(lock);
    return result;
}

int fs_fwrite(struct file *f, void *src, uint32_t n) {
    if (!f) return -EBADF;
    if (f->type == FILE_TYPE_DIR) return -EISDIR;
    if (f->type != FILE_TYPE_REG) return -EBADF;
    struct mutex *lock = &io_locks[f-file_table];
    mutex_lock(lock);
    fs_enter();
    int result = fs_fwrite_locked(f, src, n);
    fs_leave();
    mutex_unlock(lock);
    return result;
}

int fs_dir_foreach(struct inode *dp,
                   int (*cb)(const char *name, uint32_t ino, void *ctx),
                   void *ctx) {
    fs_enter();
    int result = fs_dir_foreach_locked(dp, cb, ctx);
    fs_leave();
    return result;
}

struct inode *create(char *path, uint16_t type) {
    fs_enter();
    struct inode *result = create_tx_locked(path, type);
    fs_leave();
    return result;
}

int fs_write(struct inode *ip, uint64_t offset, void *src, uint32_t n) {
    fs_enter();
    int result = write_tx_locked(ip, offset, src, n);
    fs_leave();
    return result;
}

/* 调用方持有 fs_lock。只允许缺少最后一个普通文件分量。 */
static int resolve_locked(struct inode *cwd, const char *path, int create_missing,
                          struct inode **out) {
    *out = 0;
    if (!path || !*path) return -EINVAL;
    unsigned len = 0, component = 0;
    while (path[len]) {
        if (len == 127) return -ENAMETOOLONG;
        component = path[len++] == '/' ? 0 : component + 1;
        if (component > 27) return -ENAMETOOLONG;
    }
    struct inode *cur = *path == '/' || !cwd ? root_inode : cwd;
    if (!cur) return -EIO;
    inode_get(cur);
    const char *pos = path;
    int rc = 0;
    while (*pos) {
        if (!fs_isdir(cur)) { rc = -ENOTDIR; break; }
        while (*pos == '/') ++pos;
        if (!*pos) break;
        char name[28];
        unsigned n = 0;
        while (*pos && *pos != '/') name[n++] = *pos++;
        name[n] = 0;
        uint32_t ino = dir_lookup(cur, name, 0);
        if (meta_error) { rc = meta_error; break; }
        if (!ino) {
            if (*pos || !create_missing) { rc = -ENOENT; break; }
            rc = start_change();
            if (rc) break;
            struct inode *child = create_locked(cur, name, FILE_TYPE_REG);
            rc = finish_change(child ? 0 : -ENOSPC);
            if (rc) break;
            inode_put(cur);
            cur = child;
            break;
        }
        struct inode *child = inode_by_ino(ino);
        if (!child) { rc = meta_error ? meta_error : -ENOMEM; break; }
        inode_put(cur);
        cur = child;
    }
    if (rc) inode_put(cur);
    else *out = cur;
    return rc;
}

static void bind_file(struct file *f, struct inode *ip, uint32_t access) {
    f->type = ip->disk_inode.type;
    f->ip = ip;
    f->readable = access != O_WRONLY;
    f->writable = access != O_RDONLY;
}

int file_new_inode(struct inode *ip, uint32_t access, struct file **out) {
    if (!out) return -EINVAL;
    *out = 0;
    if (!ip || access > O_RDWR) return -EINVAL;
    fs_enter();
    int rc = 0;
    if (!ip->valid || !ip->disk_inode.type) rc = -ENOENT;
    else if (fs_isdir(ip) && access != O_RDONLY) rc = -EISDIR;
    else if (!(*out = file_alloc())) rc = -ENFILE;
    else {
        inode_get(ip);
        bind_file(*out, ip, access);
    }
    fs_leave();
    return rc;
}

int fs_open_flags(struct inode *cwd, const char *path, uint32_t flags, struct file **out) {
    if (!out) return -EINVAL;
    *out = 0;
    uint32_t access = flags & 3u;
    if ((flags & ~(3u | O_CREATE | O_TRUNC)) || access == 3 ||
        ((flags & O_TRUNC) && access == O_RDONLY)) return -EINVAL;
    struct file *f = file_alloc();
    if (!f) return -ENFILE;
    fs_enter();
    struct inode *ip;
    int rc = resolve_locked(cwd, path, flags & O_CREATE, &ip);
    if (!rc && fs_isdir(ip) && access != O_RDONLY) rc = -EISDIR;
    if (!rc && (flags & O_TRUNC) && ip->disk_inode.size) {
        rc = exec_refs[ip->ino] ? -EBUSY : start_change();
        if (!rc) {
            rc = truncate_locked(ip);
            if (!rc) iupdate(ip);
            rc = finish_change(rc);
        }
    }
    if (!rc) bind_file(f, ip, access);
    else if (ip) inode_put(ip);
    fs_leave();
    if (rc) file_put(f);
    else *out = f;
    return rc;
}

int fs_open_at(struct inode *cwd, char *path, uint32_t mode, struct file **out) {
    if (out) *out = 0;
    uint32_t bits = mode & 3u;
    if (!bits) return -EINVAL;
    return fs_open_flags(cwd, path, (mode & ~3u) | (bits - 1), out);
}

int fs_lookup_dir(struct inode *cwd, const char *path, struct inode **out) {
    if (!out) return -EINVAL;
    fs_enter();
    int rc = resolve_locked(cwd, path, 0, out);
    if (!rc && !fs_isdir(*out)) {
        inode_put(*out);
        *out = 0;
        rc = -ENOTDIR;
    }
    fs_leave();
    return rc;
}

int fs_exec_open(struct inode *cwd, const char *path, struct inode **out) {
    if (!out) return -EINVAL;
    fs_enter();
    int rc = resolve_locked(cwd, path, 0, out);
    if (!rc && fs_isdir(*out)) {
        inode_put(*out);
        *out = 0;
        rc = -EISDIR;
    }
    if (!rc) ++exec_refs[(*out)->ino];
    fs_leave();
    return rc;
}

void fs_exec_close(struct inode *ip) {
    fs_enter();
    if (!ip || !exec_refs[ip->ino]) panic("执行引用不平衡");
    --exec_refs[ip->ino];
    inode_put(ip);
    fs_leave();
}

ssize_t fs_exec_pread(struct inode *ip, void *dst, size_t n, uint64_t offset) {
    if (n > UINT32_MAX) return -EINVAL;
    return fs_read(ip, offset, dst, (uint32_t)n);
}

ssize_t file_read(struct file *f, void *dst, size_t n) {
    if (!f || !f->readable) return -EBADF;
    if (f->type == FILE_TYPE_DIR) return -EISDIR;
    if (!n) return 0;
    if (!dst || n > INT32_MAX) return -EINVAL;
    if (f->type == FILE_TYPE_PIPE) return pipe_read(pipes[f-file_table], dst, n);
    if (f->type == FILE_TYPE_CONSOLE) {
#ifdef CONFIG_UART_RX
        return uart_read(dst, n);
#else
        return -EAGAIN;
#endif
    }
    return fs_fread(f, dst, n);
}

ssize_t file_write(struct file *f, const void *src, size_t n) {
    if (!f || !f->writable) return -EBADF;
    if (!n) return 0;
    if (!src || n > INT32_MAX) return -EINVAL;
    if (f->type == FILE_TYPE_PIPE) return pipe_write(pipes[f-file_table], src, n);
    if (f->type == FILE_TYPE_CONSOLE) {
        for (size_t i = 0; i < n; ++i) uart_putc(((const char *)src)[i]);
        return n;
    }
    return fs_fwrite(f, (void *)src, n);
}

int file_stat(struct file *f, struct stat_v1 *out) {
    if (!f || !out) return -EINVAL;
    fs_enter();
    *out = (struct stat_v1){ .version = 1, .type = f->type };
    if (f->ip) {
        out->ino = f->ip->ino;
        out->size = f->ip->disk_inode.size;
        out->nlink = f->ip->disk_inode.nlink;
    }
    fs_leave();
    return 0;
}

ssize_t file_getdents(struct file *f, struct dirent_v1 *out, size_t cap) {
    if (!f) return -EBADF;
    if (f->type != FILE_TYPE_DIR) return -ENOTDIR;
    if (!cap) return 0;
    if (!out) return -EINVAL;
    struct mutex *lock = &io_locks[f-file_table];
    mutex_lock(lock);
    fs_enter();
    size_t count = 0;
    int rc = 0;
    struct dinode_v1 *d = &f->ip->disk_inode;
    if (!dir_size_valid(d->size)) rc = -ECORRUPT;
    while (!rc && count < cap && f->offset < d->size / 32) {
        struct buf *b;
        rc = buf_hold(d->direct[f->offset / 16], &b);
        if (rc) break;
        struct disk_dirent_v1 entry = ((struct disk_dirent_v1 *)b->data)[f->offset % 16];
        buf_drop(b);
        if (entry.ino) {
            struct inode *child = inode_by_ino(entry.ino);
            if (!child) { rc = meta_error ? meta_error : -ENOMEM; break; }
            out[count] = (struct dirent_v1){ .ino = entry.ino, .type = child->disk_inode.type };
            strncpy(out[count].name, entry.name, 27);
            inode_put(child);
            ++count;
        }
        ++f->offset;
    }
    fs_leave();
    mutex_unlock(lock);
    return count ? (ssize_t)count : rc;
}

static int change_at(struct inode *cwd, const char *path, int removing) {
    if (!path || !*path) return -EINVAL;
    unsigned n = 0;
    for (unsigned i = 0; path[i]; ++i) {
        if (i == 127) return -ENAMETOOLONG;
        n = path[i] == '/' ? 0 : n + 1;
        if (n > 27) return -ENAMETOOLONG;
    }
    fs_enter();
    int rc = start_change();
    if (!rc) rc = finish_change(removing ? fs_unlink_locked(cwd, (char *)path, 1)
                                         : fs_mkdir_locked(cwd, (char *)path));
    fs_leave();
    return rc;
}

int fs_mkdir_at(struct inode *cwd, const char *path) {
    return change_at(cwd, path, 0);
}

int fs_unlink_at(struct inode *cwd, const char *path) {
    return change_at(cwd, path, 1);
}

void fs_stats(struct fsstat_v1 *out) {
    if (!out) return;
    fs_enter();
    *out = (struct fsstat_v1){
        .version = 1, .size = sizeof(*out),
        .total_data_blocks = FS_TOTAL_BLOCKS - FS_DATA_START,
        .total_inodes = FS_INODE_COUNT - 1,
        .logical_bytes_written = logical_bytes
    };
    for (unsigned i = 0; i < FS_BITMAP_BLOCKS; ++i) {
        struct buf *b = hold_meta(FS_BITMAP_START + i);
        if (!b) goto failed;
        for (unsigned j = 0; j < BPB; ++j) {
            unsigned block = i * BPB + j;
            if (block >= FS_DATA_START && block < FS_TOTAL_BLOCKS &&
                !(b->data[j / 8] & (1u << (j % 8)))) ++out->free_data_blocks;
        }
        buf_drop(b);
    }
    for (unsigned i = 0; i < FS_INODE_BLOCKS; ++i) {
        struct buf *b = hold_meta(FS_INODE_START + i);
        if (!b) goto failed;
        struct dinode_v1 *inodes = (struct dinode_v1 *)b->data;
        for (unsigned j = 0; j < 8; ++j)
            if ((i || j) && !inodes[j].type) ++out->free_inodes;
        buf_drop(b);
    }
    /* 设备计数已包含日志、安装与恢复，不能再加日志局部写次数。 */
    uint64_t journal_writes;
    journal_counts(&out->committed_txns, &out->aborted_txns,
                   &out->replayed_blocks, &journal_writes);
    out->raw_block_writes = block_successful_write_count();
    fs_leave();
    return;
failed:
    /* 契约的 void 入口没有错误返回值。拒绝交付半份统计。 */
    *out = (struct fsstat_v1){0};
    fs_leave();
}

#ifdef B_FS_V1
int fs_open(struct inode *cwd, const char *path, uint32_t flags, struct file **out) {
    return fs_open_flags(cwd, path, flags, out);
}
int fs_mkdir(struct inode *cwd, const char *path) {
    return fs_mkdir_at(cwd, path);
}
int fs_unlink(struct inode *cwd, const char *path) {
    return fs_unlink_at(cwd, path);
}
ssize_t fs_pread(struct inode *ip, void *dst, size_t n, uint64_t offset) {
    return fs_exec_pread(ip, dst, n, offset);
}
#endif
