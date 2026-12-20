#ifndef LITHEOS_FS_H
#define LITHEOS_FS_H

#include <stdint.h>
#include <stdbool.h>
#include <uapi/abi.h>
#define FS_FILE_READ 1u
#define FS_FILE_WRITE 2u
#define FS_MAX_BYTES (136u * FS_BLOCK_SIZE)
struct pipe;
struct file;
struct inode;
/* B 适配入口使用 FS_FILE_* 位。原生标志入口单独接受 O_*。 */
int fs_open_at(struct inode *, char *, uint32_t, struct file **);
int fs_open_flags(struct inode *, const char *, uint32_t, struct file **);
void fs_stats(struct fsstat_v1 *);
int fs_mkdir_at(struct inode *, const char *);
int fs_unlink_at(struct inode *, const char *);
int fs_lookup_dir(struct inode *, const char *, struct inode **);
int fs_exec_open(struct inode *, const char *, struct inode **);
void fs_exec_close(struct inode *);
ssize_t fs_exec_pread(struct inode *, void *, size_t, uint64_t);
int file_new_inode(struct inode *, uint32_t, struct file **);
int file_new_pipe(struct pipe *, bool, struct file **);
int pipe_create(struct file **, struct file **);
ssize_t file_read(struct file *, void *, size_t);
ssize_t file_write(struct file *, const void *, size_t);
int file_stat(struct file *, struct stat_v1 *);
ssize_t file_getdents(struct file *, struct dirent_v1 *, size_t);
#include "shared/fs_disk.h"

#define MAX_INODES 32

struct inode {
    uint32_t ino;
    int ref;
    int valid;
    struct dinode_v1 disk_inode;
};

// 文件对象类型（对齐契约 V1.0 stat_v1.type）
enum {
    FILE_TYPE_NONE = 0,
    FILE_TYPE_REG = 1,
    FILE_TYPE_DIR = 2,
    FILE_TYPE_CONSOLE = 3,
    FILE_TYPE_PIPE = 4,
};

struct file {
    uint32_t type;     // 见 FILE_TYPE_*；CONSOLE 对象 ip=0、offset 不使用
    struct inode *ip;
    uint32_t offset;
    int ref;
    int readable;
    int writable;
};

// ================= 函数接口声明 =================

/* 单次启动配置。默认启用日志，策略只能在首次挂载前选择。 */
enum fs_policy { FS_LOG = 0, FS_NO_LOG = 1 };
int fs_set_policy(enum fs_policy policy);
int fs_mount(void);
int fs_init(void);   // 返回 0 成功；-EINVAL 磁盘格式非法；-EIO 读盘失败
/* 
 * 返回根目录 inode 的借用指针 (Refcnt 不增加)。
 * 除非根目录被卸载，否则该指针永久有效，调用者不需要也不应该 inode_put。
 */
struct inode* fs_root(void);

/*
 * 成功返回目标 inode 的指针，且增加了一个 Refcnt。
 * 调用者用完后必须调用 inode_put。
 * 如果 iparent 不为空，则返回父目录 inode 并增加 Refcnt，调用者必须负责 put。
 */
struct inode* namei(char *path, struct inode **iparent, char *name);

/*
 * 同 namei，但可指定路径起点：
 * - start == 0 或 path 以 '/' 开头：从根目录解析（等价 namei）
 * - 否则从 start 目录解析（供进程 cwd 的相对路径使用），调用者持有 start 的引用
 * 支持多级路径（"/a/b"）与 "."、".." 分量。
 */
struct inode* namei_at(struct inode *start, char *path,
                       struct inode **iparent, char *name);

/*
 * 成功返回新创建的 inode 指针，且拥有 1 个 Refcnt。
 * 失败返回 0（会回滚已分配的资源）。调用者负责 put。
 */
struct inode* create(char *path, uint16_t type);

/*
 * 分配一个 file 对象，初始 ref = 1，ip = 0。
 * 调用者需要手动设置 ip。如果需要绑定 inode，调用者必须自己执行 inode_get(ip)，
 * 因为 file_put 在最后一次释放时会自动执行 inode_put(f->ip)。
 */
struct file* file_alloc(void);

// 引用管理
void inode_get(struct inode *ip);
void inode_put(struct inode *ip);
void file_get(struct file *f);
void file_put(struct file *f);

// 内部使用的 Inode 分配与查找
struct inode* inode_by_ino(uint32_t ino);
uint32_t inode_alloc(void);

// 块分配与释放
uint32_t block_alloc(void);
void block_free(uint32_t bno);
// 测试辅助（只读，不改变任何状态）：
// block_alloc_peek 预视 block_alloc 下一次会分配的块号（配合 buf_read_fail_block
// 定点注入“即将分配的新块”的读失败）；fs_bitmap_test 只读查询位图占用。
uint32_t block_alloc_peek(void);
int fs_bitmap_test(uint32_t bno);

// 目录操作
int dir_link(struct inode *dp, char *name, uint32_t ino);
#ifdef B_FS_V1
int fs_mkdir(struct inode *, const char *);
#else
int fs_mkdir(char *path);    // 创建目录（含 "." / ".."），失败返回 -E*
#endif
#ifdef B_FS_V1
int fs_unlink(struct inode *, const char *);
#else
int fs_unlink(char *path);   // 删除文件或空目录，失败返回 -E*
#endif

/*
 * 遍历目录 dp 的所有有效目录项，对每项调用 cb(name, ino, ctx)。
 * - 跳过 "."  / ".." （ino == dp_ino 或 ino == parent_ino 的首两项）和空槽（ino == 0）
 * - cb 返回非零值可提前终止遍历；该值作为 fs_dir_foreach 的返回值
 * - 返回 0：全部遍历完成；-ENOTDIR：dp 不是目录；-EIO：读盘失败
 * - B 的 ls/sh 用这个即可；若要用户态 readdir syscall，在 cb 里填用户缓冲区
 */
// 进程态回调在 fs_lock 内执行，禁止从回调重入文件系统。
int fs_dir_foreach(struct inode *dp,
                   int (*cb)(const char *name, uint32_t ino, void *ctx),
                   void *ctx);
// 文件读写接口
int fs_read(struct inode *ip, uint64_t offset, void *dst, uint32_t n);
int fs_write(struct inode *ip, uint64_t offset, void *src, uint32_t n);
// 文件对象接口（供 B 的 FD 表 / exec 读盘使用）
#ifdef B_FS_V1
int fs_open(struct inode *, const char *, uint32_t, struct file **);
#else
struct file* fs_open(char *path, int writable);   // 打开已存在文件，成功返回 file*(ref=1)；拒目录/不存在路径
#endif
struct file* fs_open_create(char *path, int writable); // 带 O_CREAT：不存在则创建普通文件再打开；仅普通文件
void fs_close(struct file *f);                    // 关闭：file_put，ref 归零时自动 inode_put
int fs_fread(struct file *f, void *dst, uint32_t n);  // 用 f->offset 读并推进
int fs_fwrite(struct file *f, void *src, uint32_t n); // 用 f->offset 写并推进
#ifdef B_FS_V1
ssize_t fs_pread(struct inode *, void *, size_t, uint64_t);
#else
int fs_pread(struct file *f, uint64_t offset, void *dst, uint32_t n); // 定点读，不动 f->offset（exec 回头读 ELF 头用）
#endif
int fs_isdir(struct inode *ip);                   // B 的 chdir 判目录用，避免跨模块直读 disk_inode
// ===============================================
#endif
