#ifndef LITHEOS_FS_DISK_H
#define LITHEOS_FS_DISK_H

#include <stdint.h>

#define LITHEOS_MAGIC 0x4c495448
#define FS_BLOCK_SIZE 512
#define FS_TOTAL_BLOCKS 32768
#define FS_INODE_COUNT 256
#define FS_INODE_START 20
#define FS_BITMAP_START 52
#define FS_DATA_START 60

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

#endif
