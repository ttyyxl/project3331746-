#include <assert.h>
#include <string.h>
#include "../kernel/workload.h"
#include <uapi/errno.h>
#include <uapi/syscall.h>

static int calls, finished;
static uint64_t writes(void) { return 99; }
static void observe(const struct b_event *e)
{
    assert(!strcmp(e->path,"/probe"));
    assert(b_active_op()==e->op_id);
    if (!(calls%2)) {
        assert(!strcmp(e->event,"OP_BEGIN"));
        assert(e->op_id==(unsigned)calls/2+1);
        if (!strcmp(e->op,"write")) assert(e->length==511);
    } else {
        assert(!strcmp(e->event,"OP_END"));
        assert(e->after_write_index==99 && e->return_value==-EIO);
    }
    ++calls;
}
static void finish(int status) { assert(status==-EIO); ++finished; }
static void fail(struct trapframe *tf) { tf->a0=(uint64_t)-EIO; }
int main(int argc,char **argv)
{
    assert(argc==3);
    struct b_launch c={"wrong",argv[2],"log",writes,observe,finish};
    assert(b_configure(&c)==-EINVAL);
    c.mode=argv[1];
    c.journal="invalid";
    assert(b_configure(&c)==-EINVAL);
    c.journal="no-log";
    assert(!b_configure(&c) && !strcmp(b_scenario(),argv[2]));
    assert(b_recovery_only()==!strcmp(argv[1],"recovery-only"));
    struct trapframe tf={.a2=511};
    int ops[]={SYS_WRITE,SYS_MKDIR,SYS_UNLINK,SYS_READ,SYS_CLOSE,SYS_OPEN};
    for (unsigned i=0;i<sizeof(ops)/sizeof(*ops);++i) {
        tf.a7=ops[i];
        tf.a0=3;
        b_observe(&tf,fail);
        assert((int64_t)tf.a0==-EIO && !b_active_op());
    }
    b_finish(-EIO);
    b_finish(-EIO);
    tf.a7=SYS_WRITE;
    b_observe(&tf,fail);
    assert(finished==1 && calls==(b_recovery_only()?0:6));
}
