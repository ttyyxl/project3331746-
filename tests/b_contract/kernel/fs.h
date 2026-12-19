/* Compile-only declarations for the B consumer tests. No filesystem provider. */
#ifndef LITHEOS_FS_H
#define LITHEOS_FS_H
#include <stdint.h>
#include <stdbool.h>
#include <uapi/abi.h>
#define FS_MAX_BYTES (136u * 512u)
struct inode;
struct file;
#ifdef B_FS_V1
enum { FILE_TYPE_NONE, FILE_TYPE_REG, FILE_TYPE_DIR, FILE_TYPE_CONSOLE, FILE_TYPE_PIPE };
struct file { uint32_t type; struct inode *ip; uint32_t offset; };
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
int file_new_pipe(struct pipe *p, bool write_end, struct file **out);
int fs_isdir(struct inode *ip);                   // B 的 chdir 判目录用，避免跨模块直读 disk_inode
#ifdef B_FS_V1
int fs_mount(void);
int fs_lookup_dir(struct inode *, const char *, struct inode **);
int file_stat(struct file *, struct stat_v1 *);
ssize_t file_getdents(struct file *, struct dirent_v1 *, size_t);
int file_new_console(uint32_t, struct file **);
int fs_exec_open(struct inode *,const char *,struct inode **);
ssize_t fs_pread(struct inode *,void *,size_t,uint64_t);
ssize_t fs_exec_pread(struct inode *,void *,size_t,uint64_t);
void fs_exec_close(struct inode *);
int fs_open(struct inode *, const char *, uint32_t, struct file **);
int fs_mkdir(struct inode *, const char *);
int fs_unlink(struct inode *, const char *);
void fs_stats(struct fsstat_v1 *);
#endif
#endif
