/*
 * BC-03 real RV64/QEMU lifecycle acceptance.
 *
 * This test is linked only by MODE=bc-fs-lifecycle-rv64.  It uses the real
 * C filesystem implementation and the real B process/scheduler code.  No
 * filesystem or reference-count substitutes are linked into this target.
 */
#include <stdbool.h>
#include <kernel/fs.h>
#include <kernel/panic.h>
#include <kernel/proc.h>
#include <kernel/uart.h>
#include <uapi/errno.h>

#include "../kernel/proc_internal.h"

#define BC03_TEST_PATH "/bc03rv64.bin"
#define BC03_TEST_FD 3

static struct inode *test_root;
static struct inode *test_file_inode;
static struct file *test_file;
static pid_t init_pid;
static pid_t wait_child_pid;
static pid_t orphan_child_pid;
static unsigned fork_count;

static bool bytes_equal(const char *left, const char *right, unsigned n)
{
    for (unsigned i = 0; i < n; ++i)
        if (left[i] != right[i])
            return false;
    return true;
}

void bc03_rv64_prepare_init(struct proc *p)
{
    static char payload[] = "real-disk-fd";
    char readback[4];

    if (p == NULL || p->cwd == NULL || p->fds[BC03_TEST_FD] != NULL)
        panic("BC03-RV64: invalid INIT resource setup");

    int unlink_result = fs_unlink(BC03_TEST_PATH);
    if (unlink_result != 0 && unlink_result != -ENOENT)
        panic("BC03-RV64: stale test file cleanup failed");

    struct inode *ip = create(BC03_TEST_PATH, 1);
    if (ip == NULL)
        panic("BC03-RV64: create real disk test file failed");
    int written = fs_write(ip, 0, payload, sizeof(payload) - 1);
    if (written != (int)(sizeof(payload) - 1)) {
        inode_put(ip);
        panic("BC03-RV64: write real disk test file failed");
    }
    inode_put(ip);

    struct file *f = fs_open(BC03_TEST_PATH, 1);
    if (f == NULL)
        panic("BC03-RV64: open real disk test file failed");
    if (fs_fread(f, readback, sizeof(readback)) != (int)sizeof(readback) ||
        !bytes_equal(readback, payload, sizeof(readback))) {
        fs_close(f);
        panic("BC03-RV64: readback of real disk test file failed");
    }

    test_root = fs_root();
    test_file = f;
    test_file_inode = f->ip;
    init_pid = p->pid;
    if (test_root == NULL || test_file_inode == NULL ||
        test_root->ref != 2 || test_file->ref != 1 ||
        test_file_inode->ref != 1 || test_file->offset != sizeof(readback)) {
        fs_close(f);
        panic("BC03-RV64: initial real filesystem reference state invalid");
    }

    p->fds[BC03_TEST_FD] = f;
    uart_puts("BC03-RV64: real disk file attached to INIT FD PASS\n");
}

void bc03_rv64_after_fork(struct proc *parent, struct proc *child)
{
    ++fork_count;
    if (parent == NULL || child == NULL || parent->pid != init_pid ||
        child->parent != parent || parent->cwd != test_root ||
        child->cwd != test_root || parent->fds[BC03_TEST_FD] != test_file ||
        child->fds[BC03_TEST_FD] != test_file || test_file->ref != 2 ||
        test_file->ip != test_file_inode || test_file_inode->ref != 1 ||
        test_root->ref != 3 || test_file->offset != 4)
        panic("BC03-RV64: real fork cwd/FD inheritance mismatch");

    if (fork_count == 1) {
        wait_child_pid = child->pid;
        uart_puts("BC03-RV64: fork #1 inherited real cwd+FD PASS\n");
    } else if (fork_count == 2) {
        orphan_child_pid = child->pid;
        uart_puts("BC03-RV64: fork #2 inherited real cwd+FD PASS\n");
    } else {
        panic("BC03-RV64: unexpected extra fork");
    }
}

void bc03_rv64_after_reap(pid_t pid, bool orphan_reclaimed)
{
    if (pid == wait_child_pid) {
        if (orphan_reclaimed || test_root->ref != 2 ||
            test_file->ref != 1 || test_file->ip != test_file_inode ||
            test_file_inode->ref != 1 || !test_file_inode->valid)
            panic("BC03-RV64: waited child resource release mismatch");
        uart_puts("BC03-RV64: child exit released only child refs PASS\n");
        return;
    }

    if (pid == init_pid) {
        if (orphan_reclaimed || test_root->ref != 2 ||
            test_file->ref != 1 || test_file->ip != test_file_inode ||
            test_file_inode->ref != 1 || !test_file_inode->valid)
            panic("BC03-RV64: parent exit orphan ownership mismatch");
        uart_puts("BC03-RV64: parent exit left orphan refs valid PASS\n");
        return;
    }

    if (pid == orphan_child_pid) {
        if (!orphan_reclaimed || test_root->ref != 1 ||
            test_file->ref != 0 || test_file->ip != NULL ||
            test_file_inode->ref != 0 || test_file_inode->valid ||
            proc_lookup_pid(pid) != NULL)
            panic("BC03-RV64: orphan final resource/PCB release mismatch");
        uart_puts("BC03-RV64: orphan exit released final refs and PCB PASS\n");
        uart_puts("BC03-RV64: ALL REAL FILESYSTEM LIFECYCLE CASES PASS\n");
        return;
    }

    panic("BC03-RV64: unexpected process reaped");
}

void bc03_rv64_after_wait(pid_t pid, int32_t status)
{
    if (pid != wait_child_pid || status != 31 ||
        proc_lookup_pid(pid) != NULL)
        panic("BC03-RV64: wait status or PCB reclamation mismatch");
    uart_puts("BC03-RV64: wait observed status and reclaimed child PCB PASS\n");
}
