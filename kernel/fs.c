#include "kernel/fs.h"
#include "kernel/buf.h"
#include "kernel/panic.h"
#include "uapi/errno.h" 
#include <stdint.h>
static void iupdate(struct inode *ip);      // 前向声明，定义在文件后部
static int path_extract(char *path, char *name);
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
static struct file file_table[MAX_INODES];
static struct inode *root_inode = 0; // 根目录

// 位图辅助宏...
#define BPB (512 * 8)
static void bitmap_set(uint32_t bno) {
    struct buf *b = bread(FS_BITMAP_START + (bno / BPB));
    b->data[(bno % BPB) / 8] |= (1 << (bno % 8));
    b->dirty = 1;
    if (bwrite(b) != 0) panic("bitmap_set 写失败");
}
static void bitmap_clear(uint32_t bno) {
    struct buf *b = bread(FS_BITMAP_START + (bno / BPB));
    b->data[(bno % BPB) / 8] &= ~(1 << (bno % 8));
    b->dirty = 1;
    if (bwrite(b) != 0) panic("bitmap_clear 写失败");
}
static int bitmap_test(uint32_t bno) {
    struct buf *b = bread(FS_BITMAP_START + (bno / BPB));
    return (b->data[(bno % BPB) / 8] & (1 << (bno % 8))) != 0;
}

void fs_init(void) {
    for (int i = 0; i < MAX_INODES; i++) {
        inode_table[i].valid = 0;
        inode_table[i].ref = 0;
        file_table[i].ref = 0;
    }
    // 预先加载根目录 Inode，B 随时可以拿
    root_inode = inode_by_ino(1);
    if (root_inode) {
        // root_inode 的 ref 现在是 1，全生命周期常驻
    }
}

struct inode* fs_root(void) {
    return root_inode;
}

// 上次分配到的块号。位图仍是唯一事实来源，游标只避免每次都从数据区开头重扫
// （磁盘满测试要连续分配 32k 块，从头扫是 O(n^2)）。
static uint32_t alloc_cursor = FS_DATA_START;

uint32_t block_alloc(void) {
    for (uint32_t bno = alloc_cursor; bno < FS_TOTAL_BLOCKS; bno++) {
        if (!bitmap_test(bno)) {
            bitmap_set(bno);
            alloc_cursor = bno + 1;
            return bno;
        }
    }
    for (uint32_t bno = FS_DATA_START; bno < alloc_cursor; bno++) {
        if (!bitmap_test(bno)) {
            bitmap_set(bno);
            alloc_cursor = bno + 1;
            return bno;
        }
    }
    return 0;
}

void block_free(uint32_t bno) {
    if (bno >= FS_DATA_START && bno < FS_TOTAL_BLOCKS) {
        bitmap_clear(bno);
    }
}

// 根据 ino 读盘获取
struct inode* inode_by_ino(uint32_t ino) {
    if (ino == 0 || ino >= FS_INODE_COUNT) return 0;
    for (int i = 0; i < MAX_INODES; i++) {
        if (inode_table[i].valid && inode_table[i].ino == ino) {
            inode_table[i].ref++;
            return &inode_table[i];
        }
    }
    for (int i = 0; i < MAX_INODES; i++) {
        if (!inode_table[i].valid) {
            struct inode *ip = &inode_table[i];
            uint32_t offset = ino * 64;
            uint32_t block_no = FS_INODE_START + (offset / 512);
            uint32_t in_block_offset = offset % 512;
            struct buf *b = bread(block_no);
            uint8_t *src = &b->data[in_block_offset];
            uint8_t *dst = (uint8_t *)&(ip->disk_inode);
            for (int j = 0; j < 64; j++) dst[j] = src[j];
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
        struct buf *bp = bread(FS_INODE_START + b);
        for (uint32_t k = 0; k < 512 / 64; k++) {
            uint32_t ino = b * (512 / 64) + k;
            struct dinode_v1 *dip = (struct dinode_v1 *)(bp->data + k * 64);
            if (ino == 0 || dip->type != 0) continue;
            dip->type = 1;            // 默认普通文件，create 会再覆盖为目标 type
            dip->nlink = 1;
            dip->size = 0;
            for (int i = 0; i < 8; i++) dip->direct[i] = 0;
            dip->indirect = 0;
            bp->dirty = 1;
            if (bwrite(bp) != 0) panic("inode_alloc 写失败");
            return ino;
        }
    }
    return 0;   // inode 耗尽
}
// 把指定 ino 在磁盘上标记为空闲（绕过缓存槽直接写盘）。
// 仅用于"刚被 inode_alloc 标记、但 inode_by_ino 抢缓存槽失败"的回滚：
// 此时没有任何槽持有该 inode，直接写盘与正常 iupdate 等价。
static void inode_release(uint32_t ino) {
    if (ino == 0 || ino >= FS_INODE_COUNT) return;
    uint32_t offset = ino * 64;
    struct buf *b = bread(FS_INODE_START + offset / 512);
    struct dinode_v1 *dip = (struct dinode_v1 *)(b->data + offset % 512);
    dip->type = 0;
    dip->nlink = 0;
    dip->size = 0;
    for (int i = 0; i < 8; i++) dip->direct[i] = 0;
    dip->indirect = 0;
    b->dirty = 1;
    if (bwrite(b) != 0) panic("inode_release 写失败");
}
void inode_get(struct inode *ip) {
    if (ip) ip->ref++;
}
void inode_put(struct inode *ip) {
    if (!ip || ip->ref <= 0) return;
    ip->ref--;
    if (ip->ref == 0 && ip != root_inode) {
        // 引用归零：先把当前内容持久化，再释放缓存槽供 inode_by_ino 复用。
        // 根目录由 fs_init 持有全生命周期引用（ref 恒为 1），永不进入回收分支；
        // 即便有人多 put 了根目录，也只保持缓存不驱逐，避免 root_inode 指针悬垂。
        iupdate(ip);
        ip->valid = 0;
    }
}
// File 管理
struct file* file_alloc(void) {
    for (int i = 0; i < MAX_INODES; i++) {
        if (file_table[i].ref == 0) {
            // 每次分配都完整重置，避免复用到上一个文件的残留状态
            file_table[i].ref = 1;
            file_table[i].ip = 0;
            file_table[i].offset = 0;
            file_table[i].readable = 0;
            file_table[i].writable = 0;
            return &file_table[i];
        }
    }
    return 0;
}
void file_get(struct file *f) {
    if (f && f->ref > 0) f->ref++;
}

void file_put(struct file *f) {
    if (f && f->ref > 0) {
        f->ref--;
        if (f->ref == 0 && f->ip) {
            inode_put(f->ip);
            f->ip = 0;
        }
    }
}

// ---------------- 目录操作 ----------------
// 在目录 dp 中寻找名字为 name 的项，返回对应的 ino
static uint32_t dir_lookup(struct inode *dp, char *name, uint32_t *offset_out) {
    if (dp->disk_inode.type != 2) return 0; // 不是目录
    struct buf *b;
    struct disk_dirent_v1 *de;
    
    for (uint32_t off = 0; off < dp->disk_inode.size; off += sizeof(struct disk_dirent_v1)) {
        uint32_t bno = dp->disk_inode.direct[off / 512]; // 目录只有前8个直接块（4KB）
        if (bno == 0) continue; // 空块
        b = bread(bno);
        de = (struct disk_dirent_v1 *)(b->data + (off % 512));
        if (de->ino != 0 && strncmp(de->name, name, 28) == 0) {
            if (offset_out) *offset_out = off;
            return de->ino;
        }
    }
    return 0;
}

// 在目录 dp 中写入一条记录
int dir_link(struct inode *dp, char *name, uint32_t ino) {
    if (dp->disk_inode.type != 2) return -ENOTDIR;

    struct buf *b;
    struct disk_dirent_v1 *de;

    // 1) 先在现有目录块里找空槽位（ino == 0 的 dirent）
    for (uint32_t off = 0; off < dp->disk_inode.size; off += sizeof(struct disk_dirent_v1)) {
        uint32_t bno = dp->disk_inode.direct[off / 512];
        if (bno == 0) continue;
        b = bread(bno);
        de = (struct disk_dirent_v1 *)(b->data + (off % 512));
        if (de->ino == 0) {
            de->ino = ino;
            strncpy(de->name, name, 28);
            b->dirty = 1;
            if (bwrite(b) != 0) panic("dir_link 写空槽失败");
            return 0;                 // 只动了数据块，inode 未变，无需写回
        }
    }

    // 2) 没有空槽 → 扩容到新块
    if (dp->disk_inode.size >= 8 * 512) return -ENOSPC;    // V1 目录上限 4KB

    uint32_t new_bno = block_alloc();
    if (new_bno == 0) return -ENOSPC;  // 分配失败：此时还没修改任何状态，调用方可安全回滚

    b = bread(new_bno);
    for (int i = 0; i < 512; i++) b->data[i] = 0;   // 清空新块
    de = (struct disk_dirent_v1 *)b->data;
    de->ino = ino;
    strncpy(de->name, name, 28);
    b->dirty = 1;
    if (bwrite(b) != 0) panic("dir_link 扩容写失败");
    // 3) 更新父目录 inode 并立即持久化——这是 A 指出的丢失点：
    //    以前只改了内存里的 direct[]/size，重启后目录扩容整个消失。
    dp->disk_inode.direct[dp->disk_inode.size / 512] = new_bno;
    dp->disk_inode.size += 512;
    iupdate(dp);
    return 0;
}
// 成功：返回目标 inode（ref +1，调用者须 put）；
//      若 iparent 非空，同时返回父目录（ref +1，调用者须 put）。
// 失败：返回 0，且 *iparent 置 0（不返回任何需要调用者管理的引用）。
// 拒绝：空路径、文件名超过 27 字符、多级路径（"/a/b"）。
struct inode* namei(char *path, struct inode **iparent, char *name) {
    if (path_extract(path, name) != 0) {
        if (iparent) *iparent = 0;
        return 0;
    }

    struct inode *dp = fs_root();             // 根目录借用指针，ref 由 fs_init 永久持有
    uint32_t ino = dir_lookup(dp, name, 0);
    if (ino == 0) {
        if (iparent) *iparent = 0;            // 查不到时不交付父目录引用，防误 put
        return 0;
    }

    struct inode *ip = inode_by_ino(ino);     // ref +1
    if (ip && iparent) {
        inode_get(dp);                        // 父目录 +1，归调用者所有
        *iparent = dp;
    }
    if (!ip && iparent) *iparent = 0;
    return ip;
}
// ---------------- 文件创建 create ----------------
struct inode* create(char *path, uint16_t type) {
    char name[28];
    if (path_extract(path, name) != 0) return 0;     // 非法路径（空/过长/多级）

    struct inode *dp = fs_root();                    // 借用，不增加引用
    if (dir_lookup(dp, name, 0) != 0) return 0;      // 已存在

    uint32_t ino = inode_alloc();
    if (ino == 0) return 0;                          // inode 耗尽

    struct inode *ip = inode_by_ino(ino);            // 到手 ref == 1
    if (!ip) {
        inode_release(ino);                          // 缓存槽满：回滚磁盘 inode，避免永久泄漏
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
        return 0;
    }

    return ip;    // 引用所有权：调用者 put 一次即完全释放，不再需要额外 inode_get
}
// ---------------- 目录的创建与删除 ----------------
// 创建目录：分配目录 inode -> 分配首块并预置 "." / ".." -> 链入父目录。
// 任意一步失败都回滚已分配的资源（inode / 数据块），不留半成品。
int fs_mkdir(char *path) {
    char name[28];
    struct inode *dp;
    struct inode *ip;
    struct buf *b;
    struct disk_dirent_v1 *de;
    uint32_t ino, bno;
    int r;

    if (path_extract(path, name) != 0) return -EINVAL;
    // "." / ".." 是目录内部条目，不允许作为新建名
    if (name[0] == '.' && (name[1] == 0 || (name[1] == '.' && name[2] == 0)))
        return -EINVAL;

    dp = fs_root();                          // 借用，不增加引用
    if (dir_lookup(dp, name, 0) != 0) return -EEXIST;

    ino = inode_alloc();
    if (ino == 0) return -ENOSPC;            // inode 耗尽

    ip = inode_by_ino(ino);                  // 到手 ref == 1
    if (!ip) {
        inode_release(ino);                  // 缓存槽满：回滚磁盘 inode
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
        return -ENOSPC;
    }
    b = bread(bno);
    for (int i = 0; i < 512; i++) b->data[i] = 0;
    de = (struct disk_dirent_v1 *)b->data;
    de[0].ino = ino;
    strncpy(de[0].name, ".", 28);
    de[1].ino = dp->ino;                     // ".." 指向父目录（本阶段恒为根 ino=1）
    strncpy(de[1].name, "..", 28);
    b->dirty = 1;
    if (bwrite(b) != 0) panic("fs_mkdir 写首块失败");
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
        return r;
    }

    inode_put(ip);                           // 成功：调用方不持有引用
    return 0;
}

// 删除文件或空目录。
// 顺序刻意：先清 dirent（名字立即消失）-> 回收数据块 -> 重置 inode。
// 中途崩溃只"泄漏"块，绝不留指向已释放 inode 的悬空目录项。
int fs_unlink(char *path) {
    char name[28];
    struct inode *dp = 0;
    struct inode *ip;
    struct buf *b;
    struct disk_dirent_v1 *de;
    uint32_t off, i;
    int r = 0;

    if (path_extract(path, name) != 0) return -EINVAL;
    if (name[0] == '.' && (name[1] == 0 || (name[1] == '.' && name[2] == 0)))
        return -EINVAL;                      // 不允许删 "." / ".."

    ip = namei(path, &dp, name);
    if (!ip) return -ENOENT;                 // 失败时 dp 必为 0，无引用要回收

    // 有打开的 file 引用时拒绝：避免 inode 被重分配后 file 指向错对象
    for (i = 0; i < MAX_INODES; i++) {
        if (file_table[i].ref > 0 && file_table[i].ip == ip) {
            r = -EBUSY;
            goto out;
        }
    }
    if (ip->ino == 1) {                      // 根目录不可删
        r = -EPERM;
        goto out;
    }
    // 目录为空的判定：首块 slot 2..15 全部 ino == 0
    // （dir_link 总是先填满首块再扩容，扫首块即完备，与 size 无关）
    if (ip->disk_inode.type == 2) {
        b = bread(ip->disk_inode.direct[0]);
        de = (struct disk_dirent_v1 *)b->data;
        for (i = 2; i < 512 / sizeof(struct disk_dirent_v1); i++) {
            if (de[i].ino != 0) {
                r = -ENOTEMPTY;
                goto out;
            }
        }
    }

    // 1) 清除父目录中的 dirent
    if (dir_lookup(dp, name, &off) == 0) {
        r = -ENOENT;                         // 理论不可达：namei 刚刚找到
        goto out;
    }
    b = bread(dp->disk_inode.direct[off / 512]);
    de = (struct disk_dirent_v1 *)(b->data + (off % 512));
    de->ino = 0;
    de->name[0] = 0;
    b->dirty = 1;
    if (bwrite(b) != 0) panic("fs_unlink 写 dirent 失败");

    // 2) 回收数据块（目录至多 direct[0] 一块；文件最多 8 块）
    if (ip->disk_inode.type == 2) {
        if (ip->disk_inode.direct[0] != 0) block_free(ip->disk_inode.direct[0]);
    } else {
        for (i = 0; i < 8; i++)
            if (ip->disk_inode.direct[i] != 0) block_free(ip->disk_inode.direct[i]);
    }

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
static uint32_t bmap(struct inode *ip, uint32_t bn) {
    if (bn < 8) {
        // 直接块 (0 ~ 7)
        return ip->disk_inode.direct[bn];
    }
    // 本阶段我们只支持最多 8 个直接块 (4KB)，暂不支持间接块
    return 0; 
}

// 读取文件
int fs_read(struct inode *ip, uint64_t offset, void *dst, uint32_t n) {
    if (offset >= ip->disk_inode.size) return 0; // 读越界
    if (offset + n > ip->disk_inode.size) {
        n = ip->disk_inode.size - offset; // 截断到文件末尾
    }
    
    uint32_t total = 0;
    uint8_t *buf = (uint8_t *)dst;
    
    while (total < n) {
        uint32_t bn = offset / 512; // 逻辑块号
        uint32_t off_in_block = offset % 512; // 块内偏移
        uint32_t to_read = 512 - off_in_block; // 这一块还能读多少
        if (to_read > n - total) to_read = n - total;
        
        uint32_t bno = bmap(ip, bn);
        if (bno == 0) {
            // 如果文件中间有空洞（没分配块），默认填 0
            for (uint32_t i = 0; i < to_read; i++) buf[total + i] = 0;
        } else {
            struct buf *b = bread(bno);
            uint8_t *src = &b->data[off_in_block];
            for (uint32_t i = 0; i < to_read; i++) buf[total + i] = src[i];
        }
        
        total += to_read;
        offset += to_read;
    }
    return total;
}

// 写入文件
int fs_write(struct inode *ip, uint64_t offset, void *src, uint32_t n) {
    if (offset + n > 8 * 512) return -EFBIG;   // 超出 V1 直接块上限（4KB）
    if (n == 0) return 0;

    uint32_t total = 0;
    uint8_t *buf = (uint8_t *)src;
    int size_changed = 0;

    while (total < n) {
        uint32_t bn = (uint32_t)(offset / 512);
        uint32_t off_in_block = (uint32_t)(offset % 512);
        uint32_t to_write = 512 - off_in_block;
        if (to_write > n - total) to_write = n - total;

        uint32_t bno = bmap(ip, bn);
        if (bno == 0) {
            bno = block_alloc();
            if (bno == 0) break;               // 磁盘满：就此止步，返回已写字节数
            ip->disk_inode.direct[bn] = bno;
            size_changed = 1;
            struct buf *b = bread(bno);        // 清空新块
            for (int i = 0; i < 512; i++) b->data[i] = 0;
            b->dirty = 1;
            if (bwrite(b) != 0) panic("fs_write 清空新块写失败");        }

        struct buf *b = bread(bno);
        uint8_t *dst = &b->data[off_in_block];
        for (uint32_t i = 0; i < to_write; i++) dst[i] = buf[total + i];
        b->dirty = 1;
        if (bwrite(b) != 0) panic("fs_write 写块失败");
        total += to_write;
        offset += to_write;

        if (offset > ip->disk_inode.size) {
            ip->disk_inode.size = (uint32_t)offset;
            size_changed = 1;
        }
    }

    if (size_changed) iupdate(ip);             // 统一在此处持久化 inode
    return total;                              // 0 < total < n 表示中途磁盘满；
                                               // total == 0 且 n > 0 表示第一块就分配失败
}

// ---------------- 文件对象接口（供 B 的 FD 层与 exec 使用） ----------------
// file_alloc 得到的是空对象（ip=0）；这组接口补齐
// "路径 -> 打开的文件 -> 带位移读写 -> 关闭回收" 的完整生命周期。
struct file* fs_open(char *path, int writable) {
    char name[28];
    struct inode *ip = namei(path, 0, name);
    if (!ip) return 0;
    if (ip->disk_inode.type != 1) {      // 只开普通文件，目录走目录接口
        inode_put(ip);
        return 0;
    }
    struct file *f = file_alloc();
    if (!f) { inode_put(ip); return 0; }
    f->ip = ip;                          // namei 带回的 ref 转交给 file 对象
    f->offset = 0;
    f->readable = 1;
    f->writable = writable ? 1 : 0;
    return f;
}

void fs_close(struct file *f) {
    file_put(f);                         // ref->0 时自动 inode_put(f->ip)
}

int fs_fread(struct file *f, void *dst, uint32_t n) {
    if (!f || !f->readable) return -EBADF;
    int r = fs_read(f->ip, f->offset, dst, n);
    if (r > 0) f->offset += r;
    return r;
}

int fs_fwrite(struct file *f, void *src, uint32_t n) {
    if (!f || !f->writable) return -EBADF;
    int r = fs_write(f->ip, f->offset, src, n);
    if (r > 0) f->offset += r;
    return r;
}

int fs_pread(struct file *f, uint64_t offset, void *dst, uint32_t n) {
    if (!f) return -EBADF;
    return fs_read(f->ip, offset, dst, n);   // 不推进 f->offset
}

int fs_isdir(struct inode *ip) {
    return ip && ip->disk_inode.type == 2;
}
// 把内存 inode 的 disk_inode（64B）写回磁盘 inode 区
// 提取自 inode_alloc/create/fs_write 中重复出现的三段相同的写回逻辑
static void iupdate(struct inode *ip) {
    uint32_t offset = ip->ino * 64;
    uint32_t bno = FS_INODE_START + (offset / 512);
    struct buf *b = bread(bno);
    uint8_t *dst = &b->data[offset % 512];
    uint8_t *src = (uint8_t *)&(ip->disk_inode);
    for (int j = 0; j < 64; j++) dst[j] = src[j];
    b->dirty = 1;
    if (bwrite(b) != 0) panic("iupdate 写失败");
}

// 从一级路径中提取文件名到 name（调用者缓冲区至少 28 字节）。
// 拒绝三种非法输入：空路径（"" 或 "/"）、文件名超过 27 字符（dirent name[28]）、
// 多级路径（"/a/b"，本阶段不支持）。
// 成功返回 0，失败返回 -1。
static int path_extract(char *path, char *name) {
    if (!path) return -1;
    char *p = path;
    while (*p == '/') p++;
    if (*p == 0) return -1;              // 空路径

    int i = 0;
    while (p[i] && p[i] != '/') {
        if (i >= 27) return -1;          // 文件名过长，dirent 只放得下 27 字符 + NUL
        name[i] = p[i];
        i++;
    }
    name[i] = 0;

    while (p[i] == '/') i++;             // 跳过所有尾部斜杠
    if (p[i] != 0) return -1;            // 斜杠后还有内容 → 多级路径，拒绝
    return 0;
}
