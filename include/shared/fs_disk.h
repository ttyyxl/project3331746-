#ifndef LITHEOS_FS_DISK_H
#define LITHEOS_FS_DISK_H

#include <stdint.h>

#define LITHEOS_MAGIC 0x4c495448
#define FS_BLOCK_SIZE 512
#define FS_TOTAL_BLOCKS 32768
#define FS_INODE_COUNT 256
#define FS_INODE_BLOCKS 32
#define FS_INODE_START 20
#define FS_BITMAP_START 52
#define FS_BITMAP_BLOCKS 8
#define FS_DATA_START 60
// 日志区（D7）：块 2..19，位于 inode 区之前、块 0（空）之后，不在位图管理范围。
// 与 tools/mkfs/mkfs.py 及 A 的 tools/fsck/superblock.py 的期望值严格一致。
#define FS_LOG_COMMIT_BLK 2
#define FS_LOG_DESC_BLK 3
#define FS_LOG_PAYLOAD_BLK 4
#define FS_LOG_CAPACITY 16
#define FS_ROOT_INO 1

// 磁盘 Inode 结构 (64 字节)
struct dinode_v1 {
    uint16_t type;       // 0 空闲, 1 文件, 2 目录
    uint16_t nlink;      // 硬链接数 (V1 固定为 1)
    uint32_t size;       // 文件大小
    uint32_t direct[8];  // 8个直接块指针
    uint32_t indirect;   // 1个间接块指针
    uint32_t generation; // 代际号 (用于回收重分配)
    uint32_t reserved[4];
};
// 编译期断言：确保结构体大小严格为 64 字节
_Static_assert(sizeof(struct dinode_v1) == 64, "dinode_v1 must be 64 bytes");

// 磁盘目录项结构 (32 字节)
struct disk_dirent_v1 {
    uint32_t ino;        // Inode 号
    char name[28];       // 文件名，最多 27 字节 + NUL
};
_Static_assert(sizeof(struct disk_dirent_v1) == 32, "disk_dirent_v1 must be 32 bytes");
// ---------------- 超级块（与 tools/mkfs/mkfs.py 严格对应） ----------------
// 位于块 1（字节偏移 512），整块 512 字节：前 64 字节是 16 个 uint32 字段，
// 中间补零，最后 4 字节（偏移 508）是前 508 字节的 CRC32。
#define FS_MAGIC          0x4c495448u
#define FS_SB_BLOCK       1
#define FS_SB_CRC_OFFSET  508

struct fs_superblock {
    uint32_t magic;          // 0  固定 0x4c495448
    uint32_t version;        // 1
    uint32_t block_size;     // 2  = 512
    uint32_t total_blocks;   // 3  = 32768
    uint32_t inode_count;    // 4  = 256
    uint32_t inode_start;    // 5  = 20
    uint32_t inode_blocks;   // 6  = 32
    uint32_t bitmap_start;   // 7  = 52
    uint32_t bitmap_blocks;  // 8  = 8
    uint32_t data_start;     // 9  = 60
    // D7：原 reserved[6] 拆分为日志区与根目录字段（磁盘布局不变，仅命名）。
    uint32_t log_commit;     // 10 = 2   日志 commit 记录块号
    uint32_t log_desc;       // 11 = 3   日志描述符块号
    uint32_t log_payload;    // 12 = 4   日志 payload 区起始块号
    uint32_t log_capacity;   // 13 = 16  每事务可记录的最大块数
    uint32_t root_ino;       // 14 = 1   根目录 inode 号
    uint32_t features;       // 15 = 0   特性位图（保留）
};

#endif
