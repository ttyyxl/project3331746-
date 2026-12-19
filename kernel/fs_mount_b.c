#include <kernel/fs.h>
#include <uapi/errno.h>
#include "fs_mount_b.h"

int b_fs_mount_legacy(void)
{
    /* fs_init performs recovery once. The root pointer is borrowed. */
    int rc = fs_init();
    if (rc) return rc < 0 ? rc : -EIO;
    struct inode *root = fs_root();
    return root && fs_isdir(root) ? 0 : -EIO;
}
