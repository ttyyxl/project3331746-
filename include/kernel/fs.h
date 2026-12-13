#ifndef LITHEOS_FS_H
#define LITHEOS_FS_H

#include <stdint.h>
#include "shared/fs_disk.h"

#define MAX_INODES 32

struct inode {
    uint32_t ino;
    int ref;
    int valid;
    struct dinode_v1 disk_inode;
};

struct file {
    struct inode *ip;
    uint32_t offset;
    int ref;
    int readable;
    int writable;
};

void fs_init(void);

// B 要求的接口，直接传指针增加引用
void inode_get(struct inode *ip); 
void inode_put(struct inode *ip);

// 根据 ino 查找或加载 inode（内部使用，或者提供给 namei）
struct inode* inode_by_ino(uint32_t ino); 

uint32_t inode_alloc(void);
uint32_t block_alloc(void);
void block_free(uint32_t bno);

void file_get(struct file *f);
void file_put(struct file *f);
struct file* file_alloc(void);

// 获取根目录 Inode，供 B 初始化 cwd 使用
struct inode* fs_root(void);
// 路径解析：返回目标 inode 的指针。如果找不到返回 0。iparent 用于返回父目录的 inode
struct inode* namei(char *path, struct inode **iparent, char *name);

// 创建文件：如果成功，返回带有引用的新 inode 指针
struct inode* create(char *path, uint16_t type);

// 文件读写
int fs_read(struct inode *ip, uint64_t offset, void *dst, uint32_t n);
int fs_write(struct inode *ip, uint64_t offset, void *src, uint32_t n);

// 目录操作
int dir_link(struct inode *dp, char *name, uint32_t ino);
// 读写接口
int fs_read(struct inode *ip, uint64_t offset, void *dst, uint32_t n);
int fs_write(struct inode *ip, uint64_t offset, void *src, uint32_t n);
#endif
