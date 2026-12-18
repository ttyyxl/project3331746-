#include "workload.h"
#include <uapi/errno.h>
#include <uapi/syscall.h>
#include <uapi/abi.h>

static struct b_launch config;
static uint64_t next_id, active;
static bool ended, recovery_only;

static bool equal(const char *a, const char *b)
{
    if (!a || !b) return false;
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

/* Single boot configuration, installed before INIT is published. */
int b_configure(const struct b_launch *c)
{
    static const char *const names[] = {"create","append","overwrite","mkdir","unlink","reuse"};
    if (config.emit) return -EBUSY;
    if (!c || !c->writes || !c->emit || !c->finish ||
        !(equal(c->journal,"log") || equal(c->journal,"no-log")) ||
        !(equal(c->mode,"workload") || equal(c->mode,"recovery-only"))) return -EINVAL;
    for (unsigned i=0; i<sizeof(names)/sizeof(*names); ++i) {
        if (!equal(names[i],c->scenario)) continue;
        config = *c;
        config.scenario = names[i];
        recovery_only = equal(c->mode,"recovery-only");
        return 0;
    }
    return -EINVAL;
}

const char *b_scenario(void) { return config.scenario; }
uint64_t b_active_op(void) { return active; }

void b_finish(int status)
{
    if (!ended && config.finish && !active) {
        ended = true;
        config.finish(status);
    }
}

/* Only the fixed, single-process /probe ELF runs in this build. Observe
 * modifying calls, not the open used to rewind or the descriptor close. */
void b_observe(struct trapframe *tf, void (*dispatch)(struct trapframe *))
{
    const char *op = NULL;
    if (config.emit && !ended && !recovery_only && !active) {
        if (tf->a7 == SYS_OPEN && (tf->a1 & O_CREATE)) op = "create";
        if (tf->a7 == SYS_WRITE) op = "write";
        if (tf->a7 == SYS_MKDIR) op = "mkdir";
        if (tf->a7 == SYS_UNLINK) op = "unlink";
    }
    if (!op) {
        dispatch(tf);
        return;
    }
    active = ++next_id;
    struct b_event e = {.event="OP_BEGIN", .op=op, .path="/probe", .op_id=active,
                        .length=tf->a7==SYS_WRITE ? tf->a2 : 0};
    config.emit(&e);
    dispatch(tf);
    e.event = "OP_END";
    e.return_value = (int64_t)tf->a0;
    e.after_write_index = config.writes();
    config.emit(&e);
    active = 0;
}
bool b_recovery_only(void) { return recovery_only; }
