/* Contract test only. Opaque objects record calls, never implement storage. */
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "../kernel/syscall.c"
#include "../kernel/workload.h"
struct inode { int refs; };
struct file { int refs; };
static struct inode root, dir;
static struct file file;
static struct proc task;
static int locked, pages, reads, opens, call, released, busy;
static uint64_t cursor;
static struct b_event events[8];

struct proc *proc_current(void) { return &task; }
void spin_lock(struct spinlock *l) { assert(l && !locked++); }
void spin_unlock(struct spinlock *l) { assert(l && locked-- == 1); }
void mutex_lock(struct mutex *m) { assert(m && !locked && !busy++); }
void mutex_unlock(struct mutex *m) { assert(m && busy-- == 1); }
void inode_put(struct inode *i) { assert(!locked && i->refs-- > 0); }
void file_get(struct file *f) { assert(locked && f->refs++ > 0); }
void file_put(struct file *f) { assert(!locked && f->refs-- > 0); }
void *page_alloc(void) { ++pages; return calloc(1,4096); }
void page_free(void *p) { --pages; free(p); }
void uart_puts(const char *s) { (void)s; abort(); }
_Noreturn void proc_fault(int32_t reason) { (void)reason; abort(); }
int uaccess_check(struct aspace *a,uint64_t addr,size_t n,uint32_t mode)
{
    assert(a && mode && n);
    return addr ? 0 : -EFAULT;
}
int copyinstr(struct aspace *a,char *b,uint64_t p,size_t cap)
{
    assert(a);
    if (!p) return -EFAULT;
    if (strlen((char *)p)>=cap) return -ENAMETOOLONG;
    strcpy(b,(char *)p);
    return 0;
}
int copyout(struct aspace *a,uint64_t p,const void *b,size_t n)
{ assert(a && p); memcpy((void *)p,b,n); return 0; }
int copyin(struct aspace *a,void *b,uint64_t p,size_t n)
{ assert(a && p); memcpy(b,(void *)p,n); return 0; }
int fs_lookup_dir(struct inode *cwd,const char *path,struct inode **out)
{
    assert(!locked);
    if (!strcmp(path,"bad")) return -ENOTDIR;
    *out = cwd ? &dir : &root;
    ++(*out)->refs;
    return 0;
}
int fs_open(struct inode *cwd,const char *path,uint32_t flags,struct file **out)
{
    assert(!locked && cwd==&dir && !strcmp(path,"/probe") && flags==(O_CREATE|O_WRONLY));
    ++opens;
    *out=&file;
    file.refs++;
    return 0;
}
int file_stat(struct file *f,struct stat_v1 *s)
{ assert(!locked && f->refs>=2); s->reserved=42; return 0; }
ssize_t file_getdents(struct file *f,struct dirent_v1 *s,size_t n)
{ assert(!locked && f->refs>=2 && n==64); ++reads; s->name[0]='x'; s->reserved=1; return 1; }
ssize_t file_read(struct file *f,void *b,size_t n)
{ assert(!locked && f && b); return n ? -EIO : 0; }
ssize_t file_write(struct file *f,const void *b,size_t n)
{ assert(!locked && f && b); return n==2048 ? 2048 : n ? -EIO : 0; }
int fs_exec_open(struct inode *cwd,const char *path,struct inode **out)
{ assert(busy && path && cwd); *out=cwd; ++cwd->refs; return 0; }
void fs_exec_close(struct inode *i) { inode_put(i); }
ssize_t fs_pread(struct inode *i,void *buf,size_t n,uint64_t off)
{ assert(i && buf && n<=2048); return off ? 0 : 12; }
int proc_exec_image(const void *buf,size_t n,uint64_t argv)
{ assert(buf && n==12 && !argv && dir.refs==1); return -ENOEXEC; }
static void emit(const struct b_event *e) { assert(b_active_op()==e->op_id); events[call++]=*e; }
static uint64_t writes(void) { return cursor; }
static void finish(int status) { assert(status==0); ++released; }
static void dispatch(struct trapframe *tf) { tf->a0=sys_open(tf->a0,tf->a1); ++cursor; }

int main(void)
{
    struct b_launch cfg={"workload","bad","log",writes,emit,finish};
    assert(b_configure(&cfg)==-EINVAL);
    cfg.scenario="create";
    assert(!b_configure(&cfg) && b_configure(&cfg)==-EBUSY);
    task.state=EMBRYO;
    task.aspace=(void *)&task;
    assert(!proc_init_cwd(&task) && root.refs==1);
    assert(proc_chdir(&task,"bad")==-ENOTDIR && task.cwd==&root);
    assert(!proc_chdir(&task,"ok") && !root.refs && dir.refs==1);
    struct trapframe tf={.a7=SYS_OPEN,.a1=O_CREATE|O_WRONLY};
    b_observe(&tf,dispatch);
    assert((int64_t)tf.a0==-EFAULT && !opens);
    tf.a0=(uintptr_t)"/probe";
    b_observe(&tf,dispatch);
    assert(!tf.a0 && opens==1 && call==4 && !b_active_op());
    for (int i=0;i<4;++i) {
        assert(!strcmp(events[i].event,i%2?"OP_END":"OP_BEGIN"));
        assert(events[i].op_id==(unsigned)i/2+1);
    }
    assert(events[1].return_value==-EFAULT && events[3].return_value==0);
    assert(events[3].after_write_index==2);
    struct stat_v1 st;
    struct dirent_v1 items[64];
    assert(!metadata(0,(uintptr_t)&st,0,false) && st.version==1 && !st.reserved);
    assert(metadata(0,0,1,true)==-EFAULT && reads==0);
    assert(metadata(0,0,SIZE_MAX,true)==-EOVERFLOW);
    assert(metadata(0,(uintptr_t)items,64,true)==1 && !items[0].reserved);
    assert(!metadata(0,0,0,true) && reads==1);
    char bytes[2049]={0};
    assert(sys_io(0,0,1,true)==-EFAULT && !sys_io(0,0,0,true));
    assert(sys_io(0,(uintptr_t)bytes,sizeof(bytes),true)==2048);
    assert(disk_exec((uintptr_t)"/bad",0)==-ENOEXEC && !busy);
    for (int i=1;i<NOFILE;i++) assert(fd_dup(&task,0)==i);
    assert(sys_open((uintptr_t)"/probe",O_CREATE|O_WRONLY)==-EMFILE && opens==1);
    for (int i=0;i<NOFILE;i++) assert(!fd_close(&task,i));
    assert(fd_close(&task,0)==-EBADF && !file.refs && !pages && !locked);
    fd_rollback(&task);
    assert(!dir.refs);
    b_finish(0);
    b_finish(0);
    assert(released==1);
}
