#ifndef B_WORKLOAD_H
#define B_WORKLOAD_H
#include <kernel/proc.h>

/* Private CONFIG_TEST boundary. The serial owner supplies the write cursor
 * and adds the shared BOOT identity and sequence to each borrowed record. */
struct b_event {
    const char *event, *op, *path;
    uint64_t op_id, length, after_write_index;
    int64_t return_value;
};
struct b_launch {
    const char *mode, *scenario, *journal;
    uint64_t (*writes)(void);
    void (*emit)(const struct b_event *);
    void (*finish)(int status);
};
bool b_recovery_only(void);
int b_configure(const struct b_launch *);
const char *b_scenario(void);
uint64_t b_active_op(void);
void b_observe(struct trapframe *, void (*dispatch)(struct trapframe *));
void b_finish(int status);
int b_install_args(struct aspace *);
#endif
