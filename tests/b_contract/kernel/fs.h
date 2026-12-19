/* Compile-only declarations for the B consumer tests. No filesystem provider. */
#ifndef LITHEOS_FS_H
#define LITHEOS_FS_H
#include <stdint.h>
#include <stdbool.h>
#include <uapi/abi.h>
struct inode;
#include <shared/fs_disk.h>
#define FS_MAX_BYTES (136u * FS_BLOCK_SIZE)
enum { FILE_TYPE_REG = 1, FILE_TYPE_CONSOLE = 3 };
#ifdef FD_LIFE_HOST
struct file;
#else
struct file { uint32_t type, offset; };
#endif
struct pipe;
struct inode* fs_root(void);
struct inode* namei_at(struct inode *start, char *path,
                       struct inode **iparent, char *name);
void inode_get(struct inode *ip);
void inode_put(struct inode *ip);
void file_get(struct file *f);
void file_put(struct file *f);
#define FS_FILE_READ  0x01u
#define FS_FILE_WRITE 0x02u
int fs_open_at(struct inode *cwd, char *path, uint32_t mode, struct file **out);
ssize_t file_read(struct file *f, void *kbuf, size_t n);
ssize_t file_write(struct file *f, const void *kbuf, size_t n);
int pipe_create(struct file **read_end, struct file **write_end);
int file_new_pipe(struct pipe *p, bool write_end, struct file **out);
int fs_isdir(struct inode *ip);                   // B 的 chdir 判目录用，避免跨模块直读 disk_inode
int fs_open_flags(struct inode *, const char *, uint32_t, struct file **);
int fs_lookup_dir(struct inode *, const char *, struct inode **);
int fs_mkdir_at(struct inode *, const char *);
int fs_unlink_at(struct inode *, const char *);
void fs_stats(struct fsstat_v1 *);
int file_stat(struct file *, struct stat_v1 *);
ssize_t file_getdents(struct file *, struct dirent_v1 *, size_t);
#endif
