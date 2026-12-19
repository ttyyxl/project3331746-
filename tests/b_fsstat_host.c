/* Exercise the B adapter with valid and failed provider snapshots. */
#include <assert.h>
#include <string.h>
#include "../kernel/syscall.c"

static struct proc current;
static struct fsstat_v1 data, output;
static int copies, skip, copy_error;

struct proc *proc_current(void) { return &current; }
void fs_stats(struct fsstat_v1 *out)
{
    if (!skip) *out = data;
}
int copyout(struct aspace *as, uint64_t dst, const void *src, size_t n)
{
    assert(as == current.aspace && dst == 123 && n == sizeof(output));
    ++copies;
    if (!copy_error) memcpy(&output, src, n);
    return copy_error;
}

int main(void)
{
    assert(sys_fsstat(123) == -EINVAL);
    current.aspace = (struct aspace *)&current;
    output.raw_block_writes = 99;
    assert(sys_fsstat(123) == -EIO);
    data.size = sizeof(data);
    data.version = UAPI_VERSION + 1;
    assert(sys_fsstat(123) == -EIO);
    data.version = UAPI_VERSION;
    --data.size;
    assert(sys_fsstat(123) == -EIO);
    data.size += 2;
    assert(sys_fsstat(123) == -EIO);
    skip = 1;
    assert(sys_fsstat(123) == -EIO);
    assert(!copies && output.raw_block_writes == 99);
    skip = 0;
    data.size = sizeof(data);
    data.raw_block_writes = (1ULL << 40) + 3;
    data.committed_txns = 7;
    assert(sys_fsstat(123) == 0 && copies == 1);
    assert(memcmp(&output, &data, sizeof(data)) == 0);
    copy_error = -EFAULT;
    assert(sys_fsstat(123) == -EFAULT && copies == 2);
    return 0;
}
