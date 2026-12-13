#include "kernel/fs.h"
#include "kernel/buf.h"
#include "kernel/panic.h"
#include <stdint.h>

static struct inode inode_table[MAX_INODES];
static struct file file_table[MAX_INODES];
static struct inode *root_inode = 0; // 根目录

// 位图辅助宏...
#define BPB (512 * 8)
static void bitmap_set(uint32_t bno) {
    struct buf *b = bread(FS_BITMAP_START + (bno / BPB));
    b->data[(bno % BPB) / 8] |= (1 << (bno % 8));
    b->dirty = 1;
    bwrite(b);
}
static void bitmap_clear(uint32_t bno) {
    struct buf *b = bread(FS_BITMAP_START + (bno / BPB));
    b->data[(bno % BPB) / 8] &= ~(1 << (bno % 8));
    b->dirty = 1;
    bwrite(b);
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

uint32_t block_alloc(void) {
    for (uint32_t bno = FS_DATA_START; bno < FS_TOTAL_BLOCKS; bno++) {
        if (!bitmap_test(bno)) {
            bitmap_set(bno);
            return bno;
        }
    }
    panic("block_alloc: no free blocks");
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
    panic("inode cache full");
    return 0;
}

// B 需要的：根据已有指针增加引用
void inode_get(struct inode *ip) {
    if (ip) ip->ref++;
}

void inode_put(struct inode *ip) {
    if (ip && ip->ref > 0) {
        ip->ref--;
        // 如果 ref == 0，表示缓存槽可以回收（但磁盘上的数据不删）
        // 如果是 unlink 且 nlink == 0，这里再调用 itrunc 回收块
    }
}

// File 管理
struct file* file_alloc(void) {
    for (int i = 0; i < MAX_INODES; i++) {
        if (file_table[i].ref == 0) {
            file_table[i].ref = 1;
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
