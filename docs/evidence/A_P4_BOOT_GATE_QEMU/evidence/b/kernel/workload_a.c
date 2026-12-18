#include "workload_a.h"
#include "workload.h"
#include <kernel/trace.h>
#include <kernel/panic.h>
#include <uapi/errno.h>

static bool same(const char *a, const char *b)
{
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

/* Called synchronously, never retain a pointer to the stack event.
 * A owns the sequence and inserts the current write cursor into OP_END. */
static void emit_op(const struct b_event *event)
{
    if (same(event->event, "OP_BEGIN"))
        trace_op_begin(event->op_id, event->op, event->path, event->length);
    else if (same(event->event, "OP_END"))
        trace_op_end(event->op_id, event->return_value);
    else
        panic("unexpected B operation event");
}

int b_accept_boot(const struct boot_config *c, void (*finish)(int))
{
    if (!c) return -EINVAL;
    if (b_scenario()) return -EBUSY;
    if (same(c->mode, "normal")) return 0;
    if (c->configured != 1 || !c->run_id[0] || !c->boot_id[0]) return -EINVAL;
    if (same(c->scenario, "block-probe")) return -ENOTSUP;
    struct b_launch launch = {
        .mode = c->mode, .scenario = c->scenario, .journal = c->journal,
        .writes = trace_write_count, .emit = emit_op, .finish = finish,
    };
    int result = b_configure(&launch);
    return result ? result : 1;
}

int b_read_boot(struct boot_config *config, void (*finish)(int))
{
    if (b_scenario()) return -EBUSY;
    int result = boot_config_read(config);
    return result ? result : b_accept_boot(config, finish);
}
