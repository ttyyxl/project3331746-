#include <kernel/exec.h>
#ifdef B_C_FS_MOUNT
#include <kernel/fs.h>
#include <kernel/sync.h>
#endif
#include <kernel/elf.h>
#include <kernel/mm.h>
#include <kernel/proc.h>
#include <kernel/uaccess.h>
#include <kernel/panic.h>
#include <uapi/errno.h>

#define EXEC_MAX_ARGC 16U
#define EXEC_ARGV_SLOTS (EXEC_MAX_ARGC + 1U)
#define EXEC_ARGV_BYTES (EXEC_ARGV_SLOTS * sizeof(uint64_t))
#define EXEC_ARG_STRING_CAP 2048U
_Static_assert(EXEC_ARGV_BYTES + EXEC_ARG_STRING_CAP <= PAGE_SIZE, "argv scratch");
#define EXEC_USER_STACK_PAGES 4UL
#define EXEC_USER_STACK_TOP 0x40000000UL

static size_t bounded_strlen(const char *s, size_t cap)
{
    size_t n = 0;
    while (n < cap && s[n] != '\0')
        ++n;
    return n;
}

/* Snapshot all argv pointers and strings before the old address space can be
 * replaced.  The scratch page stores offsets in its first 17 words and the
 * packed NUL-terminated strings in the remainder. */
static int snapshot_argv(struct aspace *old_as, uint64_t argv_user,
                         uint64_t *offsets, char *strings,
                         unsigned *argc_out)
{
    size_t used = 0;
    unsigned argc = 0;

    if (argv_user != 0) {
        for (unsigned i = 0; i <= EXEC_MAX_ARGC; ++i) {
            if (i > (UINT64_MAX - argv_user) / sizeof(uint64_t))
                return -EFAULT;
            uint64_t user_slot = argv_user + (uint64_t)i * sizeof(uint64_t);
            if (user_slot > UINT64_MAX - (sizeof(uint64_t) - 1))
                return -EFAULT;
            uint64_t user_string = 0;
            int result = copyin(old_as, &user_string, user_slot,
                                sizeof(user_string));
            if (result != 0)
                return result;
            if (user_string == 0) {
                *argc_out = argc;
                offsets[argc] = 0;
                return 0;
            }
            if (i == EXEC_MAX_ARGC)
                return -EFBIG;
            if (used >= EXEC_ARG_STRING_CAP)
                return -EFBIG;

            offsets[argc] = used;
            size_t remaining = EXEC_ARG_STRING_CAP - used;
            result = copyinstr(old_as, strings + used, user_string, remaining);
            if (result == -ENAMETOOLONG)
                return -EFBIG;
            if (result != 0)
                return result;

            size_t length = bounded_strlen(strings + used, remaining);
            if (length == remaining)
                return -EFBIG;
            used += length + 1;
            ++argc;
        }
    }

    offsets[argc] = 0;
    *argc_out = argc;
    return 0;
}

static int install_argv(struct aspace *next, uint64_t *argv_values,
                        const char *strings, unsigned argc)
{
    struct trapframe *tf = as_trapframe(next);
    if (tf == NULL || tf->sp > UINT64_MAX - 16)
        return -ENOEXEC;

    /* as_load_elf() maps exactly four RW/NX stack pages and initializes SP to
     * stack_top - 16.  Derive the bounds from that documented loader contract. */
    uint64_t stack_top = tf->sp + 16;
    uint64_t stack_size = EXEC_USER_STACK_PAGES * PAGE_SIZE;
    if ((stack_top & 15U) != 0 || stack_top != EXEC_USER_STACK_TOP ||
        stack_top < stack_size)
        return -ENOEXEC;
    uint64_t stack_low = stack_top - stack_size;
    uint64_t cursor = stack_top;

    /* Copy strings in reverse order, keeping argv order in the pointer vector. */
    for (unsigned i = argc; i > 0; --i) {
        uint64_t offset = argv_values[i - 1];
        if (offset >= EXEC_ARG_STRING_CAP)
            return -EFAULT;
        size_t length = bounded_strlen(strings + offset,
                                       EXEC_ARG_STRING_CAP - (size_t)offset);
        if (length == EXEC_ARG_STRING_CAP - (size_t)offset)
            return -EFBIG;
        ++length; /* Include NUL. */
        if (length > cursor - stack_low)
            return -EFBIG;
        cursor -= length;
        int result = copyout(next, cursor, strings + offset, length);
        if (result != 0)
            return result;
        argv_values[i - 1] = cursor;
    }

    if (argc >= EXEC_ARGV_SLOTS)
        return -EFBIG;
    argv_values[argc] = 0;
    uint64_t vector_bytes = ((uint64_t)argc + 1) * sizeof(uint64_t);
    uint64_t frame_bytes = sizeof(uint64_t) + vector_bytes;
    if (cursor < stack_low + frame_bytes)
        return -EFBIG;

    /* Initial stack: argc, argv[0..argc-1], NULL.  Keep SP 16-byte aligned. */
    uint64_t sp = (cursor - frame_bytes) & ~UINT64_C(15);
    if (sp < stack_low)
        return -EFBIG;
    uint64_t argv_address = sp + sizeof(uint64_t);
    uint64_t argc64 = argc;

    int result = copyout(next, sp, &argc64, sizeof(argc64));
    if (result != 0)
        return result;
    result = copyout(next, argv_address, argv_values, (size_t)vector_bytes);
    if (result != 0)
        return result;

    tf->sp = sp;
    tf->a0 = argc64;
    tf->a1 = argv_address;
    return 0;
}

int proc_exec_image(const void *image, size_t length, uint64_t argv_user)
{
    struct proc *p = proc_current();
    if (p == NULL || p->state != RUNNING)
        return -EAGAIN;

    struct aspace *old_as = proc_aspace(p);
    struct trapframe *old_tf = proc_trapframe(p);
    if (old_as == NULL || old_tf == NULL || as_trapframe(old_as) != old_tf)
        return -EINVAL;

    uint64_t *scratch = page_alloc();
    if (scratch == NULL)
        return -ENOMEM;
    char *strings = (char *)scratch + EXEC_ARGV_BYTES;
    unsigned argc = 0;
    int result = snapshot_argv(old_as, argv_user, scratch, strings, &argc);
    if (result != 0)
        goto out_scratch;

    struct aspace *next = NULL;
    result = as_load_elf(image, length, &next);
    if (result != 0)
        goto out_scratch;
    if (next == NULL) {
        result = -ENOEXEC;
        goto out_scratch;
    }

    result = install_argv(next, scratch, strings, argc);
    if (result != 0) {
        as_destroy(next);
        goto out_scratch;
    }

    struct aspace *replaced = NULL;
    result = proc_exec_commit(next, &replaced);
    if (result != 0) {
        as_destroy(next);
        goto out_scratch;
    }
    if (replaced != old_as)
        panic("exec: committed unexpected old address space");

    /* Trap entry already switched to the kernel page table.  The dispatcher
     * must return immediately on success and never touch old_tf again. */
    as_destroy(replaced);
    page_free(scratch);
    return 0;

out_scratch:
    page_free(scratch);
    return result;
}

#ifdef B_WORKLOAD
#include "workload.h"
int b_install_args(struct aspace *as)
{
    char strings[32];
    for (unsigned i=0; i<9; ++i) strings[i] = "workload"[i];
    const char *scenario = b_scenario();
    if (!scenario) return -EINVAL;
    size_t n = bounded_strlen(scenario, sizeof(strings)-9);
    if (n == sizeof(strings)-9) return -EINVAL;
    for (size_t i=0; i<=n; ++i) strings[9+i] = scenario[i];
    uint64_t argv[3] = {0,9,0};
    return install_argv(as, argv, strings, 2);
}
#endif

#ifdef B_C_FS_MOUNT
/* Serialize the bounded ELF staging area until image loading completes.
 * The filesystem owns the opened file and all disk operations. */
static unsigned char elf_buffer[(8 + 128) * 512];
static struct mutex elf_mutex;

void exec_disk_init(void)
{
    mutex_init(&elf_mutex, "exec-image");
}

int proc_exec_path(uint64_t path_user, uint64_t argv_user)
{
    struct proc *p = proc_current();
    char path[128];
    if (!p || !p->aspace || !p->cwd) return -EINVAL;
    int err = copyinstr(p->aspace, path, path_user, sizeof(path));
    if (err || !path[0]) return err ? err : -EINVAL;
    struct inode *ip = NULL;
    err = fs_exec_open(p->cwd, path, &ip);
    if (err || !ip) return err ? err : -EIO;
    mutex_lock(&elf_mutex);
    size_t n = 0;
    while (n < sizeof(elf_buffer)) {
        size_t chunk = sizeof(elf_buffer) - n;
        if (chunk > 2048) chunk = 2048;
        int r = fs_exec_pread(ip, elf_buffer + n, chunk, n);
        if (r < 0 || (size_t)r > chunk) { err = r < 0 ? r : -EIO; goto done; }
        if (!r) break;
        n += r;
    }
    if (n == sizeof(elf_buffer)) {
        unsigned char extra;
        int r = fs_exec_pread(ip, &extra, 1, n);
        if (r != 0) { err = r < 0 ? r : -EFBIG; goto done; }
    }
    err = proc_exec_image(elf_buffer, n, argv_user);
done:
    mutex_unlock(&elf_mutex);
    fs_exec_close(ip);
    return err;
}

#endif
