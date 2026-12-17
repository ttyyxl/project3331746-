/* Deterministic condition handoffs. RV64 test covers real switching. */
#include <kernel/pipe.h>
#include <kernel/proc.h>
#include <kernel/mm.h>
#include <kernel/panic.h>
#include <stdlib.h>
#include <stdio.h>
#include <setjmp.h>
#include <string.h>
#ifdef _MSC_VER
#undef ENAMETOOLONG
#undef ENOSYS
#undef ENOTEMPTY
#undef ENOTSUP
#undef EOVERFLOW
#undef ETIMEDOUT
#endif
#include <uapi/errno.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"failure %d\n",__LINE__); abort(); } } while (0)
static struct proc tasks[2], *current = tasks;
static struct pipe *p;
static int pages, action, wakes, fail;
static jmp_buf trap;
static const char *expected;
_Noreturn void panic(const char *s)
{
    CHECK(expected && !strcmp(expected,s));
    longjmp(trap,1);
}
struct proc *proc_current(void) { return current; }
void *page_alloc(void)
{
    if (fail) return NULL;
    ++pages;
    return calloc(1, PAGE_SIZE);
}
void page_free(void *v) { CHECK(pages-- == 1); free(v); }
void spin_init(struct spinlock *l,const char *s) { l->locked=0; l->name=s; }
void spin_lock(struct spinlock *l) { CHECK(!l->locked); l->locked=1; }
void spin_unlock(struct spinlock *l) { CHECK(l->locked); l->locked=0; }
void proc_wakeup(void *chan) { CHECK(chan); wakes++; }
void proc_sleep(void *chan,struct spinlock *l)
{
    CHECK(chan && l->locked && action);
    int before=wakes, op=action;
    action=0;
    spin_unlock(l);
    if (op==1) pipe_end_close(p,true);
    if (op==2) pipe_end_close(p,false);
    if (op==3) CHECK(pipe_write(p,"Q",1)==1);
    if (op==4) { char c; CHECK(pipe_read(p,&c,1)==1); }
    if (op==5) { pipe_end_close(p,false); pipe_end_close(p,true); CHECK(pages==1); }
    CHECK(wakes>before);
    spin_lock(l);
}
static struct mutex m;
static void invalid(int which,const char *msg)
{
    mutex_init(&m,"test");
    current=tasks;
    mutex_lock(&m);
    if (which==0) mutex_unlock(&m);
    if (which==1) current=tasks+1;
    expected=msg;
    if (!setjmp(trap)) {
        if (which==2) mutex_lock(&m);
        else mutex_unlock(&m);
        abort();
    }
    expected=NULL;
}
int main(void)
{
    tasks[0].pid=1; tasks[1].pid=2;
    invalid(0,"mutex_unlock: mutex is not locked");
    invalid(1,"mutex: not owner");
    invalid(2,"mutex: invalid owner or recursive acquisition");
    unsigned char a[513], b[513];
    for (int i=0;i<513;i++) a[i]=(unsigned char)i;
    fail=1; CHECK(pipe_core_create(&p)==-ENOMEM && !p); fail=0;
    CHECK(!pipe_core_create(&p));
    CHECK(pipe_read(p,NULL,0)==0 && pipe_write(p,NULL,1)==-EINVAL);
    action=3; CHECK(pipe_read(p,b,1)==1 && b[0]=='Q');
    action=4; CHECK(pipe_write(p,a,513)==513);
    CHECK(pipe_read(p,b,512)==512 && !memcmp(a+1,b,512));
    action=1; CHECK(pipe_read(p,b,1)==0);
    pipe_end_close(p,false);
    CHECK(!pipe_core_create(&p));
    action=2; CHECK(pipe_write(p,a,513)==512);
    CHECK(pipe_write(p,a,1)==-EPIPE);
    pipe_end_close(p,true);
    CHECK(!pipe_core_create(&p));
    CHECK(pipe_write(p,a,3)==3);
    pipe_end_close(p,true);
    CHECK(pipe_read(p,b,8)==3 && pipe_read(p,b,1)==0);
    pipe_end_close(p,false);
    CHECK(!pipe_core_create(&p));
    action=5; CHECK(pipe_read(p,b,1)==-EBADF);
    CHECK(!pages && !action);
    CHECK(!pipe_core_create(&p));
    pipe_end_close(p,true);
    expected="pipe: duplicate endpoint close";
    if (!setjmp(trap)) {
        pipe_end_close(p,true);
        abort();
    }
    /* Host panic interception only. Unwind the simulated condition lock. */
    free(p);
    pages--;
    CHECK(!pages);
    puts("IPC host PASS");
    return 0;
}
