#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <kernel/exec.h>
#include <kernel/elf.h>
#include <kernel/mm.h>
#include <kernel/proc.h>
#include <kernel/panic.h>
#include <uapi/errno.h>

#define OLD_USER_BASE 0x1000UL
#define OLD_USER_SIZE 0x4000UL
#define NEW_STACK_BASE 0x3fffc000UL
#define NEW_STACK_TOP 0x40000000UL
#define TEST_IMAGE_LENGTH 64U

struct aspace {
    struct trapframe tf;
    bool active;
    unsigned char stack[4 * PAGE_SIZE];
};

static struct aspace old_aspace;
static struct aspace new_aspace;
static struct proc current;
static unsigned char old_user_memory[OLD_USER_SIZE];
_Alignas(PAGE_SIZE) static unsigned char scratch_page[PAGE_SIZE];
static const unsigned char test_image[TEST_IMAGE_LENGTH] = { 0x7f, 'E', 'L', 'F' };
static bool scratch_busy;
static bool fail_page_alloc;
static bool fail_load;
static bool fail_copyout;
static bool fail_commit;
static unsigned load_calls;
static unsigned commit_calls;
static unsigned destroy_calls;
static unsigned copyout_calls;

_Noreturn void panic(const char *message)
{
    fprintf(stderr, "PANIC: %s\n", message ? message : "(null)");
    abort();
}

void *page_alloc(void)
{
    if (fail_page_alloc || scratch_busy)
        return NULL;
    scratch_busy = true;
    memset(scratch_page, 0, sizeof(scratch_page));
    return scratch_page;
}

void page_free(void *page)
{
    if (page != scratch_page || !scratch_busy)
        panic("exec host: invalid scratch free");
    memset(scratch_page, 0xa5, sizeof(scratch_page));
    scratch_busy = false;
}

struct proc *proc_current(void) { return &current; }
struct aspace *proc_aspace(struct proc *p) { return p ? p->aspace : NULL; }
struct trapframe *proc_trapframe(struct proc *p)
{ return p ? p->trapframe : NULL; }

struct trapframe *as_trapframe(struct aspace *as)
{
    if (as == NULL || !as->active)
        return NULL;
    return &as->tf;
}

void as_destroy(struct aspace *as)
{
    if (as == NULL || !as->active)
        panic("exec host: duplicate/invalid address-space destroy");
    as->active = false;
    ++destroy_calls;
}

int as_load_elf(const void *image, size_t length, struct aspace **out)
{
    ++load_calls;
    if (out == NULL)
        return -EINVAL;
    *out = NULL;
    if (fail_load)
        return -ENOEXEC;
    if (image != test_image || length != sizeof(test_image))
        return -ENOEXEC;
    memset(&new_aspace, 0, sizeof(new_aspace));
    new_aspace.active = true;
    new_aspace.tf.epc = 0x1234;
    new_aspace.tf.sp = NEW_STACK_TOP - 16;
    *out = &new_aspace;
    return 0;
}

int proc_exec_commit(struct aspace *next, struct aspace **old_out)
{
    ++commit_calls;
    if (old_out == NULL)
        return -EINVAL;
    *old_out = NULL;
    if (fail_commit)
        return -EBUSY;
    if (next == NULL || !next->active || !old_aspace.active ||
        current.aspace != &old_aspace)
        return -EINVAL;
    *old_out = current.aspace;
    current.aspace = next;
    current.trapframe = &next->tf;
    return 0;
}

int copyin(struct aspace *as, void *dst, uint64_t src, size_t len)
{
    if (as != &old_aspace || !old_aspace.active || dst == NULL ||
        src < OLD_USER_BASE || src - OLD_USER_BASE > OLD_USER_SIZE ||
        len > OLD_USER_SIZE - (size_t)(src - OLD_USER_BASE))
        return -EFAULT;
    memcpy(dst, old_user_memory + (size_t)(src - OLD_USER_BASE), len);
    return 0;
}

int copyinstr(struct aspace *as, char *dst, uint64_t src, size_t cap)
{
    if (dst == NULL)
        return -EINVAL;
    if (cap == 0)
        return -ENAMETOOLONG;
    for (size_t i = 0; i < cap; ++i) {
        int result = copyin(as, &dst[i], src + i, 1);
        if (result != 0)
            return result;
        if (dst[i] == '\0')
            return 0;
    }
    return -ENAMETOOLONG;
}

int copyout(struct aspace *as, uint64_t dst, const void *src, size_t len)
{
    ++copyout_calls;
    if (fail_copyout || as != &new_aspace || !new_aspace.active || src == NULL ||
        dst < NEW_STACK_BASE || dst > NEW_STACK_TOP ||
        len > NEW_STACK_TOP - dst)
        return -EFAULT;
    memcpy(new_aspace.stack + (size_t)(dst - NEW_STACK_BASE), src, len);
    return 0;
}

static void put_u64(uint64_t address, uint64_t value)
{
    if (address < OLD_USER_BASE || address - OLD_USER_BASE > OLD_USER_SIZE - 8)
        abort();
    memcpy(old_user_memory + (size_t)(address - OLD_USER_BASE), &value, 8);
}

static uint64_t get_new_u64(uint64_t address)
{
    if (address < NEW_STACK_BASE || address - NEW_STACK_BASE > sizeof(new_aspace.stack) - 8)
        abort();
    uint64_t value;
    memcpy(&value, new_aspace.stack + (size_t)(address - NEW_STACK_BASE), 8);
    return value;
}

static const char *get_new_string(uint64_t address)
{
    if (address < NEW_STACK_BASE || address >= NEW_STACK_TOP)
        abort();
    return (const char *)(new_aspace.stack + (size_t)(address - NEW_STACK_BASE));
}

static void reset_case(void)
{
    memset(&old_aspace, 0, sizeof(old_aspace));
    memset(&new_aspace, 0, sizeof(new_aspace));
    memset(&current, 0, sizeof(current));
    memset(old_user_memory, 0, sizeof(old_user_memory));
    memset(scratch_page, 0, sizeof(scratch_page));
    old_aspace.active = true;
    old_aspace.tf.epc = 0x8888;
    current.pid = 91;
    current.state = RUNNING;
    current.aspace = &old_aspace;
    current.trapframe = &old_aspace.tf;
    current.kstack = (void *)(uintptr_t)0x3330;
    scratch_busy = false;
    fail_page_alloc = false;
    fail_load = false;
    fail_copyout = false;
    fail_commit = false;
    load_calls = 0;
    commit_calls = 0;
    destroy_calls = 0;
    copyout_calls = 0;
}

static void setup_two_args(void)
{
    put_u64(0x1000, 0x2000);
    put_u64(0x1008, 0x2010);
    put_u64(0x1010, 0);
    memcpy(old_user_memory + (0x2000 - OLD_USER_BASE), "alpha", 6);
    memcpy(old_user_memory + (0x2010 - OLD_USER_BASE), "beta", 5);
}

static void check_successful_argv_commit(void)
{
    reset_case();
    setup_two_args();
    int result = proc_exec_image(test_image, sizeof(test_image), 0x1000);
    if (result != 0 || current.aspace != &new_aspace ||
        current.trapframe != &new_aspace.tf || !new_aspace.active ||
        old_aspace.active || destroy_calls != 1 || scratch_busy ||
        current.pid != 91 || current.kstack != (void *)(uintptr_t)0x3330)
        panic("exec host: successful commit/ownership");

    struct trapframe *tf = current.trapframe;
    if (tf->epc != 0x1234 || tf->a0 != 2 || tf->a1 != tf->sp + 8 ||
        (tf->sp & 15U) != 0 || get_new_u64(tf->sp) != 2)
        panic("exec host: argc/register/stack ABI");
    uint64_t arg0 = get_new_u64(tf->a1);
    uint64_t arg1 = get_new_u64(tf->a1 + 8);
    uint64_t arg_end = get_new_u64(tf->a1 + 16);
    if (arg0 == 0 || arg1 == 0 || arg_end != 0 ||
        strcmp(get_new_string(arg0), "alpha") != 0 ||
        strcmp(get_new_string(arg1), "beta") != 0)
        panic("exec host: argv strings/vector");
}

static void check_empty_argv(void)
{
    reset_case();
    int result = proc_exec_image(test_image, sizeof(test_image), 0);
    if (result != 0 || current.aspace != &new_aspace ||
        current.trapframe->a0 != 0 ||
        current.trapframe->a1 != current.trapframe->sp + 8 ||
        get_new_u64(current.trapframe->sp) != 0 ||
        get_new_u64(current.trapframe->a1) != 0 || old_aspace.active)
        panic("exec host: empty argv");
}

static void check_failure_rollback(void)
{
    reset_case();
    if (proc_exec_image(test_image, sizeof(test_image), UINT64_MAX-3) != -EFAULT ||
        current.aspace != &old_aspace || !old_aspace.active ||
        load_calls || commit_calls || destroy_calls || scratch_busy)
        panic("exec host: wrapping argv address");
    reset_case();
    if (proc_exec_image(test_image, sizeof(test_image), 0x9000) != -EFAULT ||
        current.aspace != &old_aspace || !old_aspace.active ||
        load_calls != 0 || commit_calls != 0 || destroy_calls != 0 || scratch_busy)
        panic("exec host: invalid argv rollback");

    reset_case();
    setup_two_args();
    fail_load = true;
    if (proc_exec_image(test_image, sizeof(test_image), 0x1000) != -ENOEXEC ||
        current.aspace != &old_aspace || !old_aspace.active ||
        commit_calls != 0 || destroy_calls != 0 || scratch_busy)
        panic("exec host: ELF load rollback");

    reset_case();
    setup_two_args();
    fail_copyout = true;
    if (proc_exec_image(test_image, sizeof(test_image), 0x1000) != -EFAULT ||
        current.aspace != &old_aspace || !old_aspace.active ||
        new_aspace.active || destroy_calls != 1 || commit_calls != 0 || scratch_busy)
        panic("exec host: argv copyout rollback");

    reset_case();
    setup_two_args();
    fail_commit = true;
    if (proc_exec_image(test_image, sizeof(test_image), 0x1000) != -EBUSY ||
        current.aspace != &old_aspace || !old_aspace.active ||
        new_aspace.active || destroy_calls != 1 || commit_calls != 1 || scratch_busy)
        panic("exec host: commit rollback");

    reset_case();
    fail_page_alloc = true;
    if (proc_exec_image(test_image, sizeof(test_image), 0) != -ENOMEM ||
        current.aspace != &old_aspace || load_calls != 0 || scratch_busy)
        panic("exec host: scratch allocation failure");
}

static void check_argument_limit(void)
{
    reset_case();
    for (unsigned i = 0; i < 16; ++i)
        put_u64(0x1000 + (uint64_t)i * 8, 0x2000);
    memset(old_user_memory + (0x2000 - OLD_USER_BASE), 'x', 127);
    if (proc_exec_image(test_image, sizeof(test_image), 0x1000) != 0)
        panic("exec host: 16 strings at 2048 bytes");

    reset_case();
    put_u64(0x1000, 0x2000);
    memset(old_user_memory + (0x2000 - OLD_USER_BASE), 'x', 2048);
    if (proc_exec_image(test_image, sizeof(test_image), 0x1000) != -EFBIG ||
        current.aspace != &old_aspace || load_calls || scratch_busy)
        panic("exec host: string budget including NUL");

    reset_case();
    for (unsigned i = 0; i < 17; ++i)
        put_u64(0x1000 + (uint64_t)i * 8, 0x2000);
    memcpy(old_user_memory + (0x2000 - OLD_USER_BASE), "x", 2);
    if (proc_exec_image(test_image, sizeof(test_image), 0x1000) != -EFBIG ||
        current.aspace != &old_aspace || load_calls != 0 || scratch_busy)
        panic("exec host: argc bound");
}

int main(void)
{
    check_successful_argv_commit();
    check_empty_argv();
    check_failure_rollback();
    check_argument_limit();
    puts("EXEC_IMAGE_HOST_SELFTEST: PASS");
    return 0;
}
