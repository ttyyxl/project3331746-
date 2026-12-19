/* Host-only B syscall boundary test. No filesystem or recovery is simulated. */
#include "../kernel/workload.h"
#include <uapi/syscall.h>
#include <uapi/errno.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned calls, count, finishes;
static int recovery_mode;
static uint64_t cursor;
static struct b_event events[8];
static uint64_t writes(void) { return cursor; }
static void emit(const struct b_event *e)
{
    assert(count < 8);
    events[count++] = *e;
}
static void finish(int status)
{
    assert(status == -ENOSYS);
    ++finishes;
}
static void dispatch(struct trapframe *tf)
{
    ++calls;
    if (recovery_mode) { assert(!b_active_op()); return; }
    if (tf->a7 == SYS_CLOSE) { assert(!b_active_op()); return; }
    assert(b_active_op() != 0);
    if (tf->a7 == SYS_WRITE) {
        ++cursor;
        tf->a0 = 3;
    } else tf->a0 = (uint64_t)(int64_t)-ENOENT;
}
int main(int argc, char **argv)
{
    int recovery = argc == 2 && !strcmp(argv[1], "recovery");
    recovery_mode = recovery;
    struct b_launch c = { recovery ? "recovery-only" : "workload",
                          "create", "log", writes, emit, finish };
    assert(b_configure(&c) == 0 && b_configure(&c) == -EBUSY);
    struct trapframe tf = {0};
    if (recovery) {
        tf.a7 = SYS_WRITE;
        b_observe(&tf, dispatch);
        assert(calls == 1 && count == 0);
    } else {
        tf.a7 = SYS_OPEN; tf.a1 = O_CREATE;
        b_observe(&tf, dispatch);
        assert(calls == 1 && count == 2 && !b_active_op());
        assert(!strcmp(events[0].event, "OP_BEGIN") && events[0].op_id == 1);
        assert(!strcmp(events[1].event, "OP_END") &&
               events[1].return_value == -ENOENT && !events[1].after_write_index);
        tf.a7 = SYS_WRITE; tf.a2 = 3;
        b_observe(&tf, dispatch);
        assert(calls == 2 && count == 4 && events[2].op_id == 2);
        assert(events[2].length == 3 && events[3].return_value == 3 &&
               events[3].after_write_index == 1 && !b_active_op());
    }
    b_finish(recovery ? 0 : -ENOSYS);
    b_finish(-ENOSYS);
    assert(finishes == 1);
    puts("B47_EVENTS: PASS");
    return 0;
}
