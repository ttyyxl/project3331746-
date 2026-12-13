#include "kernel/fs.h"
#include "kernel/buf.h"
#include "kernel/panic.h"
#include <stdint.h>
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
uint32_t inode_alloc(void) {
    // 简单线性扫描分配（根据 disk_inode.type == 0 判断空闲）
    for (uint32_t ino = 1; ino < FS_INODE_COUNT; ino++) {
        struct inode *ip = inode_by_ino(ino); // 注意：用你实际定义的获取函数名
        if (ip && ip->disk_inode.type == 0) {
            ip->disk_inode.type = 1; // 默认分配为普通文件
            ip->disk_inode.nlink = 1;
            
            // 把刚初始化的 inode 写回磁盘
            uint32_t offset = ino * 64;
            uint32_t block_no = FS_INODE_START + (offset / 512);
            struct buf *b = bread(block_no);
            uint8_t *dst = &b->data[offset % 512];
            uint8_t *src = (uint8_t *)&(ip->disk_inode);
            for (int j = 0; j < 64; j++) dst[j] = src[j];
            b->dirty = 1;
            bwrite(b);
            
            inode_put(ip); // 扫描时获取了引用，这里要还回去
            return ino;
        }
        if (ip) inode_put(ip);
    }
    return 0; // 没有空闲 inode
}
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
    if (dp->disk_inode.type != 2) return -1;
    
    struct buf *b;
    struct disk_dirent_v1 *de;
    
    // 找空槽位
    for (uint32_t off = 0; off < dp->disk_inode.size; off += sizeof(struct disk_dirent_v1)) {
        uint32_t bno = dp->disk_inode.direct[off / 512];
        if (bno == 0) continue;
        b = bread(bno);
        de = (struct disk_dirent_v1 *)(b->data + (off % 512));
        if (de->ino == 0) {
            // 找到空槽位！
            de->ino = ino;
            strncpy(de->name, name, 28);
            b->dirty = 1;
            bwrite(b);
            return 0;
        }
    }
    
    // 如果没找到空槽位，需要扩展目录大小（分配到新块）
    if (dp->disk_inode.size >= 8 * 512) return -1; // V1 目录最多 8 个直接块
    
    uint32_t new_bno = block_alloc();
    b = bread(new_bno);
    // 清空新块
    for(int i=0; i<512; i++) b->data[i] = 0;
    
    de = (struct disk_dirent_v1 *)b->data;
    de->ino = ino;
    strncpy(de->name, name, 28);
    b->dirty = 1;
    bwrite(b);
    
    // 更新目录的 inode
    dp->disk_inode.direct[dp->disk_inode.size / 512] = new_bno;
    dp->disk_inode.size += 512;
    
    // 注意：这里需要把 dp 写回磁盘，我们简化一下直接在更新 inode 时写回（见下面的 create）
    return 0;
}


// ---------------- 路径解析 namei ----------------
// 简化版 namei，只支持一级路径（比如 "/a.txt"），不支持 "/a/b"
struct inode* namei(char *path, struct inode **iparent, char *name) {
    struct inode *dp = fs_root();
    
    // 简单处理路径，跳过前面的 '/'
    char *p = path;
    while (*p == '/') p++;
    
    // 复制文件名
    int i = 0;
    while (p[i] && p[i] != '/') {
        name[i] = p[i];
        i++;
    }
    name[i] = 0;
    
    if (iparent) *iparent = dp;
    
    uint32_t ino = dir_lookup(dp, name, 0);
    if (ino == 0) return 0;
    
    return inode_by_ino(ino);
}

// ---------------- 文件创建 create ----------------
struct inode* create(char *path, uint16_t type) {
    struct inode *dp = fs_root();
    char name[32];
    
    // 提取文件名
    char *p = path;
    while (*p == '/') p++;
    int i = 0;
    while (p[i] && p[i] != '/') { name[i] = p[i]; i++; }
    name[i] = 0;
    
    // 检查是否已存在
    if (dir_lookup(dp, name, 0) != 0) return 0; // 已存在
    
    // 分配新 Inode
    uint32_t ino = inode_alloc(); // 你之前写的 inode_alloc 需要稍微改一下，让它分配 type
    if (ino == 0) return 0;
    
    struct inode *ip = inode_by_ino(ino);
    ip->disk_inode.type = type;
    ip->disk_inode.nlink = 1;
    
    // 把新 Inode 写回磁盘（简化版直接改盘）
    uint32_t offset = ino * 64;
    uint32_t bno = FS_INODE_START + (offset / 512);
    struct buf *b = bread(bno);
    uint8_t *dst = &b->data[offset % 512];
    uint8_t *src = (uint8_t *)&(ip->disk_inode);
    for (int j=0; j<64; j++) dst[j] = src[j];
    b->dirty = 1;
    bwrite(b);
    
    // 在父目录中添加链接
    dir_link(dp, name, ino);
    
    inode_get(ip); // 确保新文件返回时引用正确
    return ip;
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
    if (offset + n > 8 * 512) return -1; // 超过直接块限制 (4KB)
    
    uint32_t total = 0;
    uint8_t *buf = (uint8_t *)src;
    int size_changed = 0;
    
    while (total < n) {
        uint32_t bn = offset / 512;
        uint32_t off_in_block = offset % 512;
        uint32_t to_write = 512 - off_in_block;
        if (to_write > n - total) to_write = n - total;
        
        uint32_t bno = bmap(ip, bn);
        if (bno == 0) {
            // 如果要写新块，先分配
            bno = block_alloc();
            ip->disk_inode.direct[bn] = bno;
            size_changed = 1;
            // 清空新块
            struct buf *b = bread(bno);
            for (int i = 0; i < 512; i++) b->data[i] = 0;
            b->dirty = 1;
            bwrite(b);
        }
        
        struct buf *b = bread(bno);
        uint8_t *dst = &b->data[off_in_block];
        for (uint32_t i = 0; i < to_write; i++) dst[i] = buf[total + i];
        b->dirty = 1;
        bwrite(b);
        
        total += to_write;
        offset += to_write;
        
        if (offset > ip->disk_inode.size) {
            ip->disk_inode.size = offset;
            size_changed = 1;
        }
    }
    
    // 更新磁盘上的 Inode 大小
    if (size_changed) {
        uint32_t ino_offset = ip->ino * 64;
        uint32_t block_no = FS_INODE_START + (ino_offset / 512);
        struct buf *b = bread(block_no);
        uint8_t *dst = &b->data[ino_offset % 512];
        uint8_t *src_inode = (uint8_t *)&(ip->disk_inode);
        for (int j = 0; j < 64; j++) dst[j] = src_inode[j];
        b->dirty = 1;
        bwrite(b);
    }
    
    return total;
}
