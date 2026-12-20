/* HOST TEST STUBS ONLY. Never link these into a RISC-V kernel. */
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>

#include <kernel/fs.h>

bool host_spinlocks_held(void);

static struct inode root_inode;
static struct file shared_file;

static void require_unlocked(const char *operation)
{
    if (host_spinlocks_held()) {
        fprintf(stderr, "HOST FS: %s called while a spinlock is held\n", operation);
        abort();
    }
}

void host_fs_reset(void)
{
    root_inode.ino = 1;
    root_inode.ref = 1; /* fs_init's permanent root reference */
    root_inode.valid = 1;
    root_inode.disk_inode.type = 2;
    shared_file.ip = NULL;
    shared_file.offset = 0;
    shared_file.ref = 0;
    shared_file.readable = 0;
    shared_file.writable = 0;
}

struct inode *host_fs_root(void)
{
    return &root_inode;
}

struct file *host_fs_prepare_shared_file(unsigned descriptor_refs)
{
    if (descriptor_refs == 0 || descriptor_refs > INT32_MAX)
        abort();
    shared_file.ip = &root_inode;
    shared_file.offset = 17;
    shared_file.ref = (int)descriptor_refs;
    shared_file.readable = 1;
    shared_file.writable = 1;
    inode_get(&root_inode); /* one inode ref owned by the file object */
    return &shared_file;
}

struct inode *fs_root(void)
{
    return &root_inode;
}

void inode_get(struct inode *ip)
{
    require_unlocked("inode_get");
    if (ip == NULL || ip->ref <= 0 || ip->ref == INT32_MAX)
        abort();
    ip->ref++;
}

void inode_put(struct inode *ip)
{
    require_unlocked("inode_put");
    if (ip == NULL || ip->ref <= 0)
        abort();
    ip->ref--;
}

void file_get(struct file *f)
{
    require_unlocked("file_get");
    if (f == NULL || f->ref <= 0 || f->ref == INT32_MAX)
        abort();
    f->ref++;
}

void file_put(struct file *f)
{
    require_unlocked("file_put");
    if (f == NULL || f->ref <= 0)
        abort();
    f->ref--;
    if (f->ref == 0 && f->ip != NULL) {
        inode_put(f->ip);
        f->ip = NULL;
    }
}
