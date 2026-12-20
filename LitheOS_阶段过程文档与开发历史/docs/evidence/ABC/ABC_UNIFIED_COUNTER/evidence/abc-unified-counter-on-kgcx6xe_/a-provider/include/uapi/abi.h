#ifndef LITHEOS_UAPI_ABI_H
#define LITHEOS_UAPI_ABI_H

#include <stddef.h>
#include <stdint.h>

#define UAPI_VERSION 1

typedef int32_t pid_t;
typedef int64_t ssize_t;
typedef uint32_t blkno_t;

_Static_assert(sizeof(size_t) == 8, "V1 requires 64-bit size_t");
_Static_assert(sizeof(pid_t) == 4, "pid_t must be 32 bits");
_Static_assert(sizeof(ssize_t) == 8, "ssize_t must be 64 bits");
_Static_assert(sizeof(blkno_t) == 4, "blkno_t must be 32 bits");

/* V1 open flags.  Access mode 3 and any unknown bit return EINVAL. */
#define O_RDONLY 0
#define O_WRONLY 1
#define O_RDWR 2
#define O_CREATE 0x100
#define O_TRUNC 0x200

/* V1 fstat output. */
struct stat_v1 {
    uint32_t version;
    uint32_t type;      /* NONE=0, REG=1, DIR=2, CONSOLE=3, PIPE=4 */
    uint32_t ino;
    uint32_t nlink;
    uint64_t size;
    uint64_t reserved;
};

/* V1 getdents output; not the on-disk directory entry.
 * B01 preserves these fields.  The natural alignment is currently 4, but
 * contract 7.2's blanket 8-byte alignment wording needs A/B/C confirmation.
 * This ABI alignment is NOT frozen; do not add packed/aligned to resolve it.
 */
struct dirent_v1 {
    uint32_t ino;
    uint32_t type;
    char name[28];
    uint32_t reserved;
};

/* V1 meminfo output. */
struct meminfo_v1 {
    uint32_t version;
    uint32_t size;
    uint64_t total_pages;
    uint64_t free_pages;
    uint64_t allocated_pages;
    uint64_t alloc_failures;
};

/* V1 ps output. */
struct procinfo_v1 {
    uint32_t version;
    int32_t pid;
    int32_t ppid;
    uint32_t state;
    uint64_t user_ticks;
    uint64_t context_switches;
    uint64_t user_bytes;
    char name[16];
};

/* V1 fsstat output. */
struct fsstat_v1 {
    uint32_t version;
    uint32_t size;
    uint64_t total_data_blocks;
    uint64_t free_data_blocks;
    uint64_t total_inodes;
    uint64_t free_inodes;
    uint64_t committed_txns;
    uint64_t aborted_txns;
    uint64_t replayed_blocks;
    uint64_t raw_block_writes;
    uint64_t logical_bytes_written;
};

_Static_assert(sizeof(struct stat_v1) == 32, "stat_v1 must be 32 bytes");
_Static_assert(_Alignof(struct stat_v1) == 8, "stat_v1 must be 8-byte aligned");

_Static_assert(sizeof(struct dirent_v1) == 40, "dirent_v1 must be 40 bytes");
_Static_assert(_Alignof(struct dirent_v1) == 4, "dirent_v1 natural alignment is 4");

_Static_assert(sizeof(struct meminfo_v1) == 40, "meminfo_v1 must be 40 bytes");
_Static_assert(_Alignof(struct meminfo_v1) == 8, "meminfo_v1 must be 8-byte aligned");

_Static_assert(sizeof(struct procinfo_v1) == 56, "procinfo_v1 must be 56 bytes");
_Static_assert(_Alignof(struct procinfo_v1) == 8, "procinfo_v1 must be 8-byte aligned");

_Static_assert(sizeof(struct fsstat_v1) == 80, "fsstat_v1 must be 80 bytes");
_Static_assert(_Alignof(struct fsstat_v1) == 8, "fsstat_v1 must be 8-byte aligned");

/* V1 field offsets; these assertions do not resolve dirent_v1 alignment. */
_Static_assert(offsetof(struct stat_v1, version) == 0, "stat_v1.version offset");
_Static_assert(offsetof(struct stat_v1, type) == 4, "stat_v1.type offset");
_Static_assert(offsetof(struct stat_v1, ino) == 8, "stat_v1.ino offset");
_Static_assert(offsetof(struct stat_v1, nlink) == 12, "stat_v1.nlink offset");
_Static_assert(offsetof(struct stat_v1, size) == 16, "stat_v1.size offset");
_Static_assert(offsetof(struct stat_v1, reserved) == 24, "stat_v1.reserved offset");

_Static_assert(offsetof(struct dirent_v1, ino) == 0, "dirent_v1.ino offset");
_Static_assert(offsetof(struct dirent_v1, type) == 4, "dirent_v1.type offset");
_Static_assert(offsetof(struct dirent_v1, name) == 8, "dirent_v1.name offset");
_Static_assert(offsetof(struct dirent_v1, reserved) == 36, "dirent_v1.reserved offset");

_Static_assert(offsetof(struct meminfo_v1, version) == 0, "meminfo_v1.version offset");
_Static_assert(offsetof(struct meminfo_v1, size) == 4, "meminfo_v1.size offset");
_Static_assert(offsetof(struct meminfo_v1, total_pages) == 8, "meminfo_v1.total_pages offset");
_Static_assert(offsetof(struct meminfo_v1, free_pages) == 16, "meminfo_v1.free_pages offset");
_Static_assert(offsetof(struct meminfo_v1, allocated_pages) == 24, "meminfo_v1.allocated_pages offset");
_Static_assert(offsetof(struct meminfo_v1, alloc_failures) == 32, "meminfo_v1.alloc_failures offset");

_Static_assert(offsetof(struct procinfo_v1, version) == 0, "procinfo_v1.version offset");
_Static_assert(offsetof(struct procinfo_v1, pid) == 4, "procinfo_v1.pid offset");
_Static_assert(offsetof(struct procinfo_v1, ppid) == 8, "procinfo_v1.ppid offset");
_Static_assert(offsetof(struct procinfo_v1, state) == 12, "procinfo_v1.state offset");
_Static_assert(offsetof(struct procinfo_v1, user_ticks) == 16, "procinfo_v1.user_ticks offset");
_Static_assert(offsetof(struct procinfo_v1, context_switches) == 24, "procinfo_v1.context_switches offset");
_Static_assert(offsetof(struct procinfo_v1, user_bytes) == 32, "procinfo_v1.user_bytes offset");
_Static_assert(offsetof(struct procinfo_v1, name) == 40, "procinfo_v1.name offset");

_Static_assert(offsetof(struct fsstat_v1, version) == 0, "fsstat_v1.version offset");
_Static_assert(offsetof(struct fsstat_v1, size) == 4, "fsstat_v1.size offset");
_Static_assert(offsetof(struct fsstat_v1, total_data_blocks) == 8, "fsstat_v1.total_data_blocks offset");
_Static_assert(offsetof(struct fsstat_v1, free_data_blocks) == 16, "fsstat_v1.free_data_blocks offset");
_Static_assert(offsetof(struct fsstat_v1, total_inodes) == 24, "fsstat_v1.total_inodes offset");
_Static_assert(offsetof(struct fsstat_v1, free_inodes) == 32, "fsstat_v1.free_inodes offset");
_Static_assert(offsetof(struct fsstat_v1, committed_txns) == 40, "fsstat_v1.committed_txns offset");
_Static_assert(offsetof(struct fsstat_v1, aborted_txns) == 48, "fsstat_v1.aborted_txns offset");
_Static_assert(offsetof(struct fsstat_v1, replayed_blocks) == 56, "fsstat_v1.replayed_blocks offset");
_Static_assert(offsetof(struct fsstat_v1, raw_block_writes) == 64, "fsstat_v1.raw_block_writes offset");
_Static_assert(offsetof(struct fsstat_v1, logical_bytes_written) == 72, "fsstat_v1.logical_bytes_written offset");

#endif /* LITHEOS_UAPI_ABI_H */
