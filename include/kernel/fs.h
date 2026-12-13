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

#endif
