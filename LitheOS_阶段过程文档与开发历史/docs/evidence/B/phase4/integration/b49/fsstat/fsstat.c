#include <assert.h>
#include <string.h>
#include <stdio.h>
#include <kernel/proc.h>
#include <kernel/syscall.h>
#include <uapi/errno.h>
#include <kernel/uaccess.h>
#include <kernel/fs.h>
static struct proc current;
static struct fsstat_v1 data, output;
static int copies, skip, copy_error, calls;
static struct proc *active;
struct proc *proc_current(void) { return active; }
void fs_stats(struct fsstat_v1 *out)
{
    struct fsstat_v1 zero = {0};
    assert(!memcmp(out, &zero, sizeof(zero)));
    ++calls;
    if (!skip) *out = data;
}
int copyout(struct aspace *as, uint64_t dst, const void *src, size_t n)
{
    assert(as == current.aspace && dst == 123 && n == sizeof(output));
    ++copies;
    if (!copy_error) memcpy(&output, src, n);
    return copy_error;
}
static int64_t invoke(void)
{
    struct trapframe tf = {.a7=SYS_FSSTAT,.a0=123};
    syscall_dispatch(&tf);
    return (int64_t)tf.a0;
}
int main(void)
{
    _Static_assert(sizeof(data)==80, "V1 layout");
    assert(invoke()==-EINVAL);
    active=&current;
    assert(invoke()==-EINVAL && !calls);
    current.aspace=(struct aspace *)&current;
    output.raw_block_writes=99;
    assert(invoke()==-EIO);
    data.size=sizeof(data);
    data.version=UAPI_VERSION+1;
    assert(invoke()==-EIO);
    data.version=UAPI_VERSION;
    data.size=sizeof(data)-1;
    assert(invoke()==-EIO);
    data.size=sizeof(data)+1;
    assert(invoke()==-EIO);
    skip=1;
    assert(invoke()==-EIO);
    assert(!copies && output.raw_block_writes==99 && calls==5);
    puts("invalid provider / missing context: PASS (7, no copyout)");
    skip=0;
    data.size=sizeof(data);
    data.raw_block_writes=(1ULL<<40)+3;
    data.committed_txns=7;
    data.logical_bytes_written=0x1234567812345678ULL;
    assert(invoke()==0 && copies==1 && !memcmp(&output,&data,sizeof(data)));
    data.raw_block_writes=0;
    assert(invoke()==0 && copies==2 && !memcmp(&output,&data,sizeof(data)));
    copy_error=-EFAULT;
    assert(invoke()==-EFAULT && copies==3);
    puts("80-byte snapshot, high 64-bit and zero writes, copyout EFAULT: PASS (3)");
    puts("FSSTAT_DISPATCH: 10/10 PASS");
}
