#ifndef LITHEOS_UAPI_ERRNO_H
#define LITHEOS_UAPI_ERRNO_H

/*
 * LitheOS V1 error numbers.
 *
 * Values are fixed by the interface contract and must not be renumbered.
 * Kernel interfaces return negative values, for example -EPERM or -ENOSYS.
 * Do not redefine these names as negative numbers.
 *
 * Keep one definition per line so host tools can parse them reliably.
 */

#define EPERM 1          /* operation not permitted */
#define ENOENT 2         /* path does not exist */
#define EIO 5            /* device or persistence failure */
#define ENOEXEC 8        /* unsupported or corrupt ELF */
#define EBADF 9          /* invalid fd or wrong access direction */
#define ECHILD 10        /* no child process to wait for */
#define EAGAIN 11        /* temporary resource shortage */
#define ENOMEM 12        /* out of memory */
#define EFAULT 14        /* invalid user address or permission */
#define EBUSY 16         /* busy, for example unlink of an open file */
#define EEXIST 17        /* object already exists */
#define ENOTDIR 20       /* path component is not a directory */
#define EISDIR 21        /* directory used as a regular file */
#define EINVAL 22        /* invalid argument, flag, or range */
#define ENFILE 23        /* global file objects exhausted */
#define EMFILE 24        /* per-process fd table exhausted */
#define EFBIG 27         /* file size limit exceeded */
#define ENOSPC 28        /* disk blocks or inodes exhausted */
#define EPIPE 32         /* pipe has no reader; V1 has no signals */
#define ENAMETOOLONG 36  /* path or name too long */
#define ENOSYS 38        /* syscall not provided */
#define ENOTEMPTY 39     /* directory not empty */
#define EOVERFLOW 75     /* integer or sequence overflow */
#define ENOTSUP 95       /* capability not supported */
#define ETIMEDOUT 110    /* device or test timeout */
#define ECORRUPT 200     /* LitheOS: corrupt disk or log structure */
#define ELOGFULL 201     /* LitheOS: transaction capacity exceeded */

#endif /* LITHEOS_UAPI_ERRNO_H */
