/* Consumer only: independent process per launch, never parses fw_cfg. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../kernel/workload.h"
#include <uapi/errno.h>
#include <uapi/syscall.h>

static int ends, status, dispatched, events;
static uint64_t writes(void) { return 9; }
static void emit(const struct b_event *e)
{
    assert(e->op_id == b_active_op() && e->op_id == 1);
    if (!events) {
        assert(!strcmp(e->event,"OP_BEGIN") && e->length == 513);
        b_finish(0); /* cannot terminate in the middle of a pair */
        assert(!ends);
    } else {
        assert(events == 1 && !strcmp(e->event,"OP_END"));
        assert(e->return_value == -EIO && e->after_write_index == 9);
    }
    ++events;
}
static void finish(int s) { ++ends; status=s; }
static void dispatch(struct trapframe *tf) { ++dispatched; tf->a0=(uint64_t)-EIO; }

int main(int argc, char **argv)
{
    assert(argc==4);
    char mode[32], name[32], journal[32];
    assert(strlen(argv[1])<sizeof mode && strlen(argv[2])<sizeof name &&
           strlen(argv[3])<sizeof journal);
    strcpy(mode,argv[1]);
    strcpy(name,argv[2]);
    strcpy(journal,argv[3]);
    struct b_launch c={mode,name,journal,writes,emit,finish};
    assert(b_configure(NULL)==-EINVAL);
#define BAD(field, value) do { struct b_launch bad=c; bad.field=(value); \
    assert(b_configure(&bad)==-EINVAL && !b_scenario() && !b_active_op()); } while (0)
    BAD(mode,NULL); BAD(mode,"normal"); BAD(mode,""); BAD(mode,"workload ");
    BAD(scenario,NULL); BAD(scenario,""); BAD(scenario,"createX"); BAD(scenario,"../create");
    BAD(journal,NULL); BAD(journal,""); BAD(journal,"LOG"); BAD(journal,"log\n");
    BAD(writes,NULL); BAD(emit,NULL); BAD(finish,NULL);
    assert(!events && !ends && !b_configure(&c));
    mode[0]=name[0]=journal[0]=0;
    assert(b_configure(&c)==-EBUSY && !strcmp(b_scenario(),argv[2]));
    int recovery=!strcmp(argv[1],"recovery-only");
    assert(b_recovery_only()==recovery);
    struct trapframe tf={.a7=SYS_WRITE,.a2=513};
    b_observe(&tf,dispatch);
    assert(dispatched==1 && (int64_t)tf.a0==-EIO && events==(recovery?0:2));
    b_finish(recovery ? 0 : -EIO);
    b_finish(0);
    assert(ends==1 && status==(recovery ? -ENOSYS : -EIO));
    b_observe(&tf,dispatch);
    assert(dispatched==2 && events==(recovery?0:2) && !b_active_op());
    printf("%s %s %s invalid=16 events=%d finish=%d\n",argv[1],argv[2],argv[3],events,status);
}
