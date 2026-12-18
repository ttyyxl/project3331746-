/* Optional phase3 verification. Real processes, page tables and scheduler. */
#include <kernel/proc.h>
#include "../kernel/proc_internal.h"
#include <kernel/pipe.h>
#include <kernel/mm.h>
#include <kernel/panic.h>
#include <kernel/uart.h>
#include <uapi/errno.h>
#define CHECK(x) do { if (!(x)) panic("B verify: " #x); } while (0)
uint64_t b_initial_pages;
static struct mutex gate;
static struct pipe *data, *ack;
static struct proc *worker[2];
static unsigned char bytes[PIPE_CAP];
static pid_t ids[2], init_id;
static struct proc *initial;
enum { NEW, INIT, WORK, DONE };
static int phase;
static volatile unsigned entered, resumed;
static volatile bool owner_ready;
enum { LOCK_WAIT=1, EMPTY_WAIT=2, FULL_WAIT=4 };

void b_register_init(struct proc *p)
{
    CHECK(phase == NEW && p && p->pid == 1);
    initial = p;
    init_id = p->pid;
    phase = INIT;
}

static uint64_t exits, switches, ticks, preempted;

static void metric(const char *name, uint64_t n)
{
    char buf[21];
    unsigned i = sizeof(buf);
    buf[--i] = 0;
    do {
        buf[--i] = '0' + n % 10;
        n /= 10;
    } while (n);
    uart_puts(name);
    uart_puts(buf+i);
}

/* Under table_lock, before clear_slot. No reference to a retired PCB later. */
int b_role(struct proc *p)
{
    if (phase == INIT && p->state == ZOMBIE) {
        ++exits;
        switches += p->context_switches;
        ticks += p->user_ticks;
        if (p->user_ticks && p->context_switches >= 2)
            ++preempted;
    }
    if (phase == INIT && initial == p && init_id == p->pid)
        return 1;
    if (phase == WORK)
        for (int i = 0; i < 2; i++)
            if (worker[i] == p && ids[i] == p->pid)
                return i+2;
    return 0;
}

/* Called only at real scheduler transitions, never by a polling observer. */
void b_sleep_event(struct proc *p, void *chan, bool back)
{
    int role = b_role(p);
    if (role < 2)
        return;
    unsigned bit = chan == &gate ? LOCK_WAIT :
                   role == 2 ? EMPTY_WAIT : FULL_WAIT;
    if (back) {
        CHECK((entered & bit) && !(resumed & bit));
        resumed |= bit;
    } else {
        CHECK(!(entered & bit));
        entered |= bit;
    }
}

static void await_wait(unsigned bit)
{
    while (!(entered & bit))
        proc_yield();
}

static void exercise(struct proc *p)
{
    unsigned char ch = 42;
    if (p == worker[0]) {
        mutex_lock(&gate);
        owner_ready = true;
        await_wait(LOCK_WAIT);
        mutex_unlock(&gate);
        CHECK(pipe_read(data, &ch, 1) == 1 && ch == 42);
        await_wait(FULL_WAIT);
        pipe_end_close(ack, false);
        CHECK(pipe_read(data, &ch, 1) == 0);
        pipe_end_close(data, false);
    } else {
        while (!owner_ready)
            proc_yield();
        mutex_lock(&gate);
        mutex_unlock(&gate);
        await_wait(EMPTY_WAIT);
        CHECK(pipe_write(ack, bytes, PIPE_CAP) == PIPE_CAP);
        CHECK(pipe_write(data, &ch, 1) == 1);
        pipe_end_close(data, true);
        CHECK(pipe_write(ack, &ch, 1) == -EPIPE);
        pipe_end_close(ack, true);
    }
    proc_exit(0);
}

void b_after_reap(int role, pid_t pid, int32_t status)
{
    static struct procinfo_v1 record;
    CHECK(!proc_lookup_pid(pid));
    if (role == 1) {
        CHECK(phase == INIT && pid == init_id && status == 7);
        metric("B4 exits=", exits);
        metric(" switches=", switches);
        metric(" user_ticks=", ticks);
        metric(" multi_dispatch_with_ticks=", preempted);
        metric(" free_pages=", page_free_count());
        uart_puts("\n");
#ifdef __riscv
        CHECK(preempted >= 3);
#else
        CHECK(exits == 1 && switches >= 1); /* Host starts only INIT. */
#endif
        initial = NULL;
        CHECK(proc_snapshot(&record, 1) == 0);
        CHECK(page_free_count() == b_initial_pages);
        uart_puts("B verify: INIT reclaimed and shell returned\n");
        mutex_init(&gate, "verify");
        CHECK(!pipe_core_create(&data) && !pipe_core_create(&ack));
        for (int i=0; i<2; ++i) {
            struct aspace *as = NULL;
            CHECK(!proc_reserve_slot(&worker[i]));
            ids[i] = worker[i]->pid;
            CHECK(!as_create(&as));
            CHECK(!proc_bind_aspace(worker[i], as));
            CHECK(!proc_prepare_first_run(worker[i], exercise));
            CHECK(!proc_publish_runnable(worker[i]));
        }
        phase = WORK;
        return;
    }
    CHECK(phase == WORK && role >= 2 && role <= 3 && !status);
    CHECK(ids[role-2] == pid);
    ids[role-2] = 0;
    worker[role-2] = NULL;
    if (ids[0] || ids[1])
        return;
    CHECK(entered == (LOCK_WAIT|EMPTY_WAIT|FULL_WAIT) && resumed == entered);
    CHECK(!proc_snapshot(&record, 1) && !proc_ready_validate() && !gate.locked);
    CHECK(page_free_count() == b_initial_pages);
    phase = DONE;
    uart_puts("B verify: mutex pipe and post-reap PASS\n");
    uart_puts("P3-03-B10: B-owned production runtime closure PASS\n");
}

#ifdef __riscv
/* Scheduler stack, after a real idle interrupt and after both reaps. */
void b_idle_resumed(void)
{
    static bool reported;
    if (phase != DONE || reported)
        return;
    struct procinfo_v1 row;
    CHECK(!proc_current() && !proc_snapshot(&row, 1));
    CHECK(!proc_ready_validate() && page_free_count() == b_initial_pages);
    reported = true;
    uart_puts("B4 COMPLETE idle-resumed live=0 pages=baseline\n");
}
#endif
