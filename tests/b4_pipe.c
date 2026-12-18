/* Exercise real B allocation, publication, dup, close, and failure rollback.
 * The only file wrappers here are counted, opaque provider test objects. */
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <kernel/pipe.h>
#include "../kernel/syscall.c"

static struct proc task;
struct file { struct pipe *pipe; int refs; bool writer; };
static struct file ends[2];
static int held, pages, fault;
enum { PAGE_FAIL=1, READ_FAIL, WRITE_FAIL, COPY_FAIL, READ_NULL, WRITE_NULL };

struct proc *proc_current(void) { return &task; }
void spin_init(struct spinlock *l,const char *name) { l->name=name; }
void spin_lock(struct spinlock *l) { assert(l && !held++); }
void spin_unlock(struct spinlock *l) { assert(l && held--==1); }
void proc_wakeup(void *chan) { assert(chan && held); }
void proc_sleep(void *chan,struct spinlock *l) { (void)chan; (void)l; abort(); }
_Noreturn void panic(const char *s) { (void)s; abort(); }
void *page_alloc(void)
{
    assert(!held);
    if (fault==PAGE_FAIL) return NULL;
    ++pages;
    return calloc(1,4096);
}
void page_free(void *p) { assert(!held && pages--==1); free(p); }
void file_get(struct file *f) { assert(held && f->refs++>0); }
void file_put(struct file *f)
{
    assert(!held && f && f->refs>0);
    if (!--f->refs) pipe_end_close(f->pipe,f->writer);
}
int file_new_pipe(struct pipe *p,bool writer,struct file **out)
{
    assert(!held && !ends[writer].refs);
    if (fault==(writer?WRITE_FAIL:READ_FAIL)) return -ENFILE;
    if (fault==(writer?WRITE_NULL:READ_NULL)) return 0;
    ends[writer]=(struct file){p,1,writer};
    *out=&ends[writer];
    return 0;
}
int uaccess_check(struct aspace *a,uint64_t addr,size_t n,uint32_t mode)
{
    assert(a && n==8 && mode==U_WRITE);
    return addr ? 0 : -EFAULT;
}
int copyout(struct aspace *a,uint64_t dst,const void *src,size_t n)
{
    assert(a && !held && !task.fds[0] && !task.fds[1] && task.fd_reserved==3);
    if (fault==COPY_FAIL) return -EFAULT;
    memcpy((void *)dst,src,n);
    return 0;
}
static void clean(void)
{
    assert(!pages && !held && !ends[0].refs && !ends[1].refs && !task.fd_reserved);
    for (int i=0;i<NOFILE;i++) assert(!task.fds[i]);
}
int main(void)
{
    task.aspace=(void *)&task;
    int pair[2]={-1,-1};
    uint64_t dst=(uintptr_t)pair;
    assert(sys_pipe(0)==-EFAULT);
    clean();
    for (int i=0;i<NOFILE-1;i++) task.fds[i]=ends;
    assert(sys_pipe(dst)==-EMFILE && !pages && !task.fd_reserved);
    memset(task.fds,0,sizeof(task.fds));
    int errors[]={0,-ENOMEM,-ENFILE,-ENFILE,-EFAULT,-EIO,-EIO};
    for (fault=PAGE_FAIL;fault<=WRITE_NULL;++fault) {
        assert(sys_pipe(dst)==errors[fault]);
        assert(pair[0]==-1 && pair[1]==-1);
        clean();
    }
    fault=0;
    for (int i=0;i<128;i++) {
        assert(!sys_pipe(dst) && pair[0]==0 && pair[1]==1);
        assert(fd_dup(&task,1)==2 && !fd_close(&task,1));
        char ch=0;
        assert(pipe_write(ends[1].pipe,"z",1)==1);
        assert(pipe_read(ends[0].pipe,&ch,1)==1 && ch=='z');
        assert(!fd_close(&task,2) && pipe_read(ends[0].pipe,&ch,1)==0);
        assert(!fd_close(&task,0));
        clean();
    }
}
