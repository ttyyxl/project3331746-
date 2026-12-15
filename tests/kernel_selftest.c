/* Target-only unit tests, not a user ecall/U-mode integration test. */
#include <kernel/arch.h>
#include <kernel/panic.h>
#include <kernel/mm.h>
#include <kernel/proc.h>
#include <kernel/runqueue.h>
#include <kernel/syscall.h>
#include <kernel/uart.h>
#include <uapi/errno.h>

#include "../kernel/proc_internal.h"

#ifndef B_TEST_CASE
#define B_TEST_CASE 0
#endif

#if B_TEST_CASE == 3
/* Test-local clearing: aggregate zero-initialization can make GCC emit a
 * memset libcall even with -ffreestanding/-fno-builtin.  Volatile byte
 * stores keep this test independent of a libc/runtime memory helper.
 * Only CASE 3 exercises the SYS_EXIT diagnostic path. */
static void test_zero(void *dst, size_t size)
{
    volatile unsigned char *bytes = (volatile unsigned char *)dst;
    for (size_t i = 0; i < size; i++)
        bytes[i] = 0;
}
#endif

/*
 * B-side binding contract test double.  It models only A's public borrowed
 * getter/destructor boundary; it does not implement or inspect A's private
 * address-space internals and is not linked into the production kernel.
 */
struct test_aspace {
    struct trapframe tf;
    bool active;
};
static struct test_aspace binding_test_aspaces[NPROC];
static unsigned binding_test_destroy_count;

static void require(bool condition, const char *message);

static struct test_aspace *find_test_aspace(struct aspace *as)
{
    for (size_t i = 0; i < NPROC; i++)
        if (as == (struct aspace *)&binding_test_aspaces[i])
            return &binding_test_aspaces[i];
    return NULL;
}

static struct aspace *create_test_aspace(void)
{
    for (size_t i = 0; i < NPROC; i++) {
        if (binding_test_aspaces[i].active)
            continue;
        binding_test_aspaces[i].active = true;
        return (struct aspace *)&binding_test_aspaces[i];
    }
    panic("binding test: test aspace table exhausted");
}

struct trapframe *as_trapframe(struct aspace *as)
{
    struct test_aspace *storage = find_test_aspace(as);
    return storage != NULL && storage->active ? &storage->tf : NULL;
}

void as_destroy(struct aspace *as)
{
    struct test_aspace *storage = find_test_aspace(as);
    if (storage == NULL || !storage->active)
        panic("binding test: invalid/double aspace destroy");
    storage->active = false;
    binding_test_destroy_count++;
}

static void check_aspace_binding(struct proc *p, struct proc *other)
{
    struct aspace *as = create_test_aspace();
    struct aspace *unknown = (struct aspace *)(uintptr_t)1;
    unsigned destroyed_before = binding_test_destroy_count;

    require(proc_bind_aspace(NULL, as) == -EINVAL, "bind null proc");
    require(proc_bind_aspace(p, NULL) == -EINVAL, "bind null aspace");
    require(proc_bind_aspace(p, unknown) == -EINVAL, "reject missing A trapframe");
    require(proc_aspace(p) == NULL && proc_trapframe(p) == NULL,
            "failed bind preserves empty PCB");

    require(proc_bind_aspace(p, as) == 0, "bind valid aspace");
    require(proc_aspace(p) == as &&
            proc_trapframe(p) == as_trapframe(as),
            "bind publishes matching aspace/trapframe");
    require(proc_bind_aspace(p, as) == -EBUSY, "reject duplicate bind");
    require(proc_bind_aspace(other, as) == -EBUSY,
            "reject second process owning same aspace");
    require(proc_aspace(other) == NULL && proc_trapframe(other) == NULL,
            "duplicate owner rejection preserves other PCB");

    require(proc_unbind_aspace(p) == 0, "unbind destroys owned aspace");
    require(proc_aspace(p) == NULL && proc_trapframe(p) == NULL &&
            binding_test_destroy_count == destroyed_before + 1,
            "unbind clears pair and destroys once");
    require(proc_unbind_aspace(p) == 0 &&
            binding_test_destroy_count == destroyed_before + 1,
            "unbind is idempotent");
}

static void require(bool condition, const char *message)
{
    if (!condition)
        panic(message);
}

static uint64_t sie_state(void)
{
    uint64_t state = arch_irq_save();
    arch_irq_restore(state);
    return state;
}

static void check_locks(void)
{
    struct spinlock a, b, c;
    spin_init(&a, "a");
    spin_init(&b, "b");
    spin_init(&c, "c");
    require(!spin_holding(&a), "initial holding");
    uint64_t original = arch_irq_save();

    for (unsigned enabled = 0; enabled < 2; enabled++) {
        uint64_t entry = enabled ? ARCH_SSTATUS_SIE : 0;
        arch_irq_restore(entry);
        spin_lock(&a);
        require(spin_holding(&a) && !spin_holding(&b) && sie_state() == 0,
                "single lock and holding ownership");
        spin_unlock(&a);
        require(sie_state() == entry && !spin_holding(&a), "single restore");

        spin_lock(&a);
        require(spin_holding(&a) && sie_state() == 0, "outer lock");
        spin_lock(&b);
        spin_lock(&c);
        require(spin_holding(&a) && spin_holding(&b) && spin_holding(&c),
                "three nested locks report held");
        spin_unlock(&c);
        require(sie_state() == 0 && spin_holding(&a) && spin_holding(&b) &&
                !spin_holding(&c), "inner restore and holding state");
        spin_unlock(&b);
        require(sie_state() == 0 && spin_holding(&a) && !spin_holding(&b),
                "middle restore and holding state");
        spin_unlock(&a);
        require(sie_state() == entry && !spin_holding(&a), "final restore");
        require(sie_state() == entry, "holding changed SIE");
    }
    arch_irq_restore(original);
    uart_puts("B spin nested/SIE/holding tests: OK\n");
}

static void fill_trapframe(struct trapframe *tf, uint64_t number)
{
    uint64_t *words = (uint64_t *)tf;
    for (size_t i = 0; i < sizeof(*tf) / sizeof(*words); i++)
        words[i] = UINT64_C(0xb000000000000000) + i * UINT64_C(0x10001);
    tf->a7 = number;
}

static void check_dispatch_result(struct trapframe *tf, uint64_t number,
                                  uint64_t expected_a0, const char *message)
{
    uint64_t before[sizeof(*tf) / sizeof(uint64_t)];
    fill_trapframe(tf, number);
    uint64_t *words = (uint64_t *)tf;
    for (size_t i = 0; i < sizeof(*tf) / sizeof(uint64_t); i++)
        before[i] = words[i];

    syscall_dispatch(tf);
    require(tf->a0 == expected_a0, message);
    for (size_t i = 0; i < sizeof(*tf) / sizeof(uint64_t); i++) {
        if (i == offsetof(struct trapframe, a0) / sizeof(uint64_t))
            continue;
        require(words[i] == before[i], "syscall changed non-a0 register");
    }
}

static void check_processes(void)
{
    struct proc *slots[NPROC];
    struct procinfo_v1 info[NPROC];
    proc_init();
    require(proc_current() == NULL, "initial current");
    require(proc_pid(NULL) == -1 && proc_aspace(NULL) == NULL &&
            proc_trapframe(NULL) == NULL, "null accessors");
    require(proc_snapshot(NULL, 0) == 0 && proc_snapshot(info, NPROC) == 0,
            "initial snapshot");
    for (size_t i = 0; i < NPROC; i++) {
        require(proc_reserve_slot(&slots[i]) == 0, "reserve slot");
        require(slots[i]->state == EMBRYO && proc_pid(slots[i]) > 0,
                "reservation state");
        require(proc_aspace(slots[i]) == NULL && proc_trapframe(slots[i]) == NULL,
                "reservation resources");
        require(slots[i]->kstack != NULL && proc_kstack_top(slots[i]) ==
                (uint64_t)(uintptr_t)slots[i]->kstack + PAGE_SIZE &&
                proc_kstack_top(slots[i]) % 16 == 0, "reservation stack");
        for (size_t j = 0; j < i; j++)
            require(proc_pid(slots[i]) != proc_pid(slots[j]), "duplicate pid");
    }
    check_aspace_binding(slots[0], slots[1]);
    struct proc *extra = slots[0];
    require(proc_reserve_slot(&extra) == -EAGAIN && extra == NULL, "full table");
    require(proc_snapshot(info, 2) == 2, "snapshot truncation");
    require(proc_snapshot(info, NPROC) == NPROC, "snapshot count");
    for (size_t i = 0; i < NPROC; i++)
        require(info[i].version == 1 && info[i].pid == proc_pid(slots[i]) &&
                info[i].state == EMBRYO && info[i].ppid == 0 &&
                info[i].user_ticks == 0 && info[i].context_switches == 0 &&
                info[i].user_bytes == 0 && info[i].name[0] == '\0', "snapshot fields");
    pid_t last = proc_pid(slots[NPROC - 1]);
    for (size_t i = 0; i < NPROC; i++)
        proc_release_slot(slots[i]);
    require(proc_snapshot(info, NPROC) == 0, "released snapshot");
    require(proc_reserve_slot(&extra) == 0 && proc_pid(extra) > last,
            "pid reuse within boot");
    proc_release_slot(extra);
    uart_puts("B proc reservation/PID/snapshot tests: OK\n");
}

#if B_TEST_CASE == 6
static struct proc *scheduler_test_procs[3];
static volatile unsigned scheduler_test_step;
#endif

static _Noreturn void first_run_test_entry(struct proc *p)
{
#if B_TEST_CASE == 6
    /*
     * Executed only by CASE 6 after A's real context switch enters the B
     * first-run trampoline.  The FIFO trace and stack canary validate process
     * continuation across repeated cooperative yields.
     */
    volatile uint64_t stack_canary =
        (uint64_t)(uint32_t)p->pid ^ UINT64_C(0x5a17c0de9b31);
    for (;;) {
        unsigned step = scheduler_test_step;
        if (step >= 6 || p != scheduler_test_procs[step % 3])
            panic("scheduler target: FIFO execution order mismatch");
        if (stack_canary !=
            ((uint64_t)(uint32_t)p->pid ^ UINT64_C(0x5a17c0de9b31)))
            panic("scheduler target: process stack canary corrupted");
        scheduler_test_step = step + 1;
        if (scheduler_test_step == 6) {
            if (proc_ready_validate() != 0)
                panic("scheduler target: invariant failed after six handoffs");
            uart_puts("B_SCHEDULER_CONTEXT_SWITCH: PASS\n");
            uart_puts("B_V01_SELFTEST: PASS\n");
            for (;;)
                __asm__ volatile("wfi");
        }
        proc_yield();
        if (proc_current() != p || p->state != RUNNING)
            panic("scheduler target: yielded process resumed incorrectly");
        if (stack_canary !=
            ((uint64_t)(uint32_t)p->pid ^ UINT64_C(0x5a17c0de9b31)))
            panic("scheduler target: process stack canary corrupted after yield");
    }
#else
    /* Earlier target cases validate the prepared target, not its execution. */
    (void)p;
    for (;;) { }
#endif
}

#if B_TEST_CASE == 7
static struct proc *sleep_test_procs[3];
static struct spinlock sleep_test_lock;
static int sleep_test_channel;
static int sleep_test_other_channel;
static volatile bool sleep_test_condition;
static volatile unsigned sleep_test_completed;

static _Noreturn void sleep_test_entry(struct proc *p)
{
    if (p == sleep_test_procs[0] || p == sleep_test_procs[1]) {
        spin_lock(&sleep_test_lock);
        while (!sleep_test_condition)
            proc_sleep(&sleep_test_channel, &sleep_test_lock);
        if (!spin_holding(&sleep_test_lock))
            panic("sleep target: condition lock not reacquired");
        spin_unlock(&sleep_test_lock);
        sleep_test_completed++;
        proc_yield();
        for (;;) __asm__ volatile("wfi");
    }

    if (p == sleep_test_procs[2]) {
        spin_lock(&sleep_test_lock);
        sleep_test_condition = true;
        proc_wakeup(&sleep_test_other_channel);
        if (sleep_test_procs[0]->state != SLEEPING ||
            sleep_test_procs[1]->state != SLEEPING)
            panic("sleep target: unrelated channel woke a waiter");
        proc_wakeup(&sleep_test_channel);
        if (sleep_test_procs[0]->state != RUNNABLE ||
            sleep_test_procs[1]->state != RUNNABLE)
            panic("sleep target: wakeup did not publish all waiters");
        spin_unlock(&sleep_test_lock);
        proc_yield();
        if (proc_current() != p || sleep_test_completed != 2 ||
            proc_ready_validate() != 0)
            panic("sleep target: awakened processes did not complete");
        uart_puts("B_SLEEP_WAKEUP: PASS\n");
        uart_puts("B_V01_SELFTEST: PASS\n");
        for (;;) __asm__ volatile("wfi");
    }
    panic("sleep target: unknown process entry");
}

static void prepare_sleep_test(void)
{
    spin_init(&sleep_test_lock, "sleep-condition");
    sleep_test_condition = false;
    sleep_test_completed = 0;
    for (size_t i = 0; i < 3; i++) {
        struct proc *p = NULL;
        require(proc_reserve_slot(&p) == 0,
                "sleep target reserve process");
        require(proc_bind_aspace(p, create_test_aspace()) == 0,
                "sleep target bind address space");
        require(proc_prepare_first_run(p, &sleep_test_entry) == 0,
                "sleep target prepare entry");
        require(proc_publish_runnable(p) == 0,
                "sleep target publish process");
        sleep_test_procs[i] = p;
    }
    require(proc_ready_validate() == 0,
            "sleep target initial scheduler invariant");
}
#endif

#if B_TEST_CASE == 9
static struct proc *timed_sleep_test_procs[3];
static volatile unsigned timed_sleep_test_completed;
static uint64_t timed_sleep_test_start_tick;

static _Noreturn void timed_sleep_test_entry(struct proc *p)
{
    if (p == timed_sleep_test_procs[0] || p == timed_sleep_test_procs[1]) {
        uint64_t before = proc_uptime_ticks();
        if (proc_sleep_ticks(0) != 0 || proc_uptime_ticks() != before)
            panic("timed sleep target: zero tick was not immediate");
        if (proc_sleep_ticks(UINT64_MAX) != -EOVERFLOW ||
            proc_uptime_ticks() != before || proc_current() != p ||
            p->state != RUNNING)
            panic("timed sleep target: overflowing deadline was not rejected");
        if (proc_sleep_ticks(2) != 0)
            panic("timed sleep target: sleep returned an error");
        if (proc_current() != p || p->state != RUNNING ||
            proc_uptime_ticks() < timed_sleep_test_start_tick + 2)
            panic("timed sleep target: resumed before deadline");
        if ((p == timed_sleep_test_procs[0] &&
             timed_sleep_test_completed != 0) ||
            (p == timed_sleep_test_procs[1] &&
             timed_sleep_test_completed != 1))
            panic("timed sleep target: FIFO wake order mismatch");
        timed_sleep_test_completed++;
        proc_yield();
        for (;;) __asm__ volatile("wfi");
    }

    if (p == timed_sleep_test_procs[2]) {
        if (timed_sleep_test_procs[0]->state != SLEEPING ||
            timed_sleep_test_procs[1]->state != SLEEPING)
            panic("timed sleep target: both waiters did not block");
        proc_tick(false);
        if (timed_sleep_test_procs[0]->state != SLEEPING ||
            timed_sleep_test_procs[1]->state != SLEEPING)
            panic("timed sleep target: waiter woke before deadline");
        proc_tick(false);
        if (timed_sleep_test_procs[0]->state != RUNNABLE ||
            timed_sleep_test_procs[1]->state != RUNNABLE ||
            proc_ready_validate() != 0)
            panic("timed sleep target: simultaneous expiry failed");
        proc_yield();
        if (proc_current() != p || timed_sleep_test_completed != 2 ||
            proc_ready_validate() != 0)
            panic("timed sleep target: FIFO waiters did not complete");
        uart_puts("B_TIMED_SLEEP_WAKEUP: PASS\n");
        uart_puts("B_V01_SELFTEST: PASS\n");
        for (;;) __asm__ volatile("wfi");
    }
    panic("timed sleep target: unknown process entry");
}

static void prepare_timed_sleep_test(void)
{
    timed_sleep_test_completed = 0;
    timed_sleep_test_start_tick = proc_uptime_ticks();
    for (size_t i = 0; i < 3; i++) {
        struct proc *p = NULL;
        require(proc_reserve_slot(&p) == 0,
                "timed sleep target reserve process");
        require(proc_bind_aspace(p, create_test_aspace()) == 0,
                "timed sleep target bind address space");
        require(proc_prepare_first_run(p, &timed_sleep_test_entry) == 0,
                "timed sleep target prepare entry");
        require(proc_publish_runnable(p) == 0,
                "timed sleep target publish process");
        timed_sleep_test_procs[i] = p;
    }
    require(proc_ready_validate() == 0,
            "timed sleep target initial scheduler invariant");
}
#endif

#if B_TEST_CASE == 10
static struct proc *exit_test_procs[3];
static struct aspace *exit_test_aspaces[3];
static pid_t exit_test_pids[3];
static uint64_t exit_test_free_pages_before;
static unsigned exit_test_destroy_count_before;

static _Noreturn void exit_test_entry(struct proc *p)
{
    if (p == exit_test_procs[0]) {
        if (proc_current() != p || p->state != RUNNING ||
            p->kstack == NULL || p->aspace == NULL || p->trapframe == NULL)
            panic("exit target: first process did not start correctly");

        /* This process must never resume after publishing ZOMBIE. */
        proc_exit(-37);
        panic("exit target: proc_exit returned");
    }

    if (p == exit_test_procs[1]) {
        struct proc *first = exit_test_procs[0];
        if (first->state != ZOMBIE || first->exit_status != -37 ||
            first->pid != exit_test_pids[0] || first->kstack != NULL ||
            first->aspace != NULL || first->trapframe != NULL ||
            proc_kstack_top(first) != 0)
            panic("exit target: first process metadata/reap mismatch");
        if (page_free_count() != exit_test_free_pages_before + 1 ||
            binding_test_destroy_count !=
                exit_test_destroy_count_before + 1 ||
            as_trapframe(exit_test_aspaces[0]) != NULL)
            panic("exit target: first process resources not reaped exactly once");
        if (proc_ready_validate() != 0)
            panic("exit target: invariant failed after first reap");

        /* Exercise the fault path through the same deferred-reap protocol. */
        proc_fault(-5);
        panic("exit target: proc_fault returned");
    }

    if (p == exit_test_procs[2]) {
        struct proc *first = exit_test_procs[0];
        struct proc *second = exit_test_procs[1];
        struct procinfo_v1 snapshot[NPROC];
        size_t count = proc_snapshot(snapshot, NPROC);
        bool saw_first = false;
        bool saw_second = false;

        if (proc_current() != p || p->state != RUNNING ||
            p->kstack == NULL || p->aspace == NULL || p->trapframe == NULL)
            panic("exit target: final verifier process invalid");

        if (first->state != ZOMBIE || first->exit_status != -37 ||
            first->pid != exit_test_pids[0] ||
            first->kstack != NULL || first->aspace != NULL ||
            first->trapframe != NULL || proc_kstack_top(first) != 0)
            panic("exit target: normal-exit zombie not retained");
        if (second->state != ZOMBIE || second->exit_status != 251 ||
            second->pid != exit_test_pids[1] ||
            second->kstack != NULL || second->aspace != NULL ||
            second->trapframe != NULL || proc_kstack_top(second) != 0)
            panic("exit target: fault-exit zombie not retained");

        if (page_free_count() != exit_test_free_pages_before + 2 ||
            binding_test_destroy_count !=
                exit_test_destroy_count_before + 2 ||
            as_trapframe(exit_test_aspaces[0]) != NULL ||
            as_trapframe(exit_test_aspaces[1]) != NULL)
            panic("exit target: resources not reclaimed exactly once");

        if (count != 3)
            panic("exit target: process snapshot count mismatch");
        for (size_t i = 0; i < count; i++) {
            if (snapshot[i].pid == exit_test_pids[0] &&
                snapshot[i].state == ZOMBIE)
                saw_first = true;
            if (snapshot[i].pid == exit_test_pids[1] &&
                snapshot[i].state == ZOMBIE)
                saw_second = true;
        }
        if (!saw_first || !saw_second)
            panic("exit target: zombie metadata absent from snapshot");

        if (proc_ready_validate() != 0)
            panic("exit target: scheduler invariant failed after both reaps");

        uart_puts("B_PROCESS_EXIT_REAP: PASS\n");
        uart_puts("B_V01_SELFTEST: PASS\n");
        for (;;)
            __asm__ volatile("wfi");
    }

    panic("exit target: unknown process entry");
}

static void prepare_exit_test(void)
{
    for (size_t i = 0; i < 3; i++) {
        struct proc *p = NULL;
        require(proc_reserve_slot(&p) == 0,
                "exit target reserve process");
        exit_test_procs[i] = p;
        exit_test_pids[i] = p->pid;
        exit_test_aspaces[i] = create_test_aspace();
        require(proc_bind_aspace(p, exit_test_aspaces[i]) == 0,
                "exit target bind test address space");
        require(proc_prepare_first_run(p, &exit_test_entry) == 0,
                "exit target prepare first-run context");
        require(proc_publish_runnable(p) == 0,
                "exit target publish process");
    }

    /* Snapshot after all three kernel stacks have been allocated. */
    exit_test_free_pages_before = page_free_count();
    exit_test_destroy_count_before = binding_test_destroy_count;

    require(proc_ready_validate() == 0,
            "exit target initial scheduler invariant");
}
#endif

#if B_TEST_CASE == 8
static struct proc *mutex_test_procs[2];
static struct mutex mutex_test_lock;
static volatile unsigned mutex_test_stage;

static _Noreturn void mutex_test_entry(struct proc *p)
{
    if (p == mutex_test_procs[0]) {
        mutex_lock(&mutex_test_lock);
        mutex_test_stage = 1;
        proc_yield();
        if (proc_current() != p || mutex_test_stage != 1)
            panic("mutex target: owner did not resume after contender slept");
        mutex_unlock(&mutex_test_lock);
        mutex_test_stage = 2;
        proc_yield();
        for (;;) __asm__ volatile("wfi");
    }

    if (p == mutex_test_procs[1]) {
        if (mutex_test_stage != 1)
            panic("mutex target: contender started before owner");
        mutex_lock(&mutex_test_lock);
        if (mutex_test_stage != 2 || mutex_test_lock.locked != 1)
            panic("mutex target: contender acquired before owner unlock");
        mutex_unlock(&mutex_test_lock);
        mutex_test_stage = 3;
        if (proc_ready_validate() != 0)
            panic("mutex target: scheduler invariant failed");
        uart_puts("B_SLEEPING_MUTEX: PASS\n");
        uart_puts("B_V01_SELFTEST: PASS\n");
        for (;;) __asm__ volatile("wfi");
    }
    panic("mutex target: unknown process entry");
}

static void prepare_mutex_test(void)
{
    mutex_init(&mutex_test_lock, "target-mutex");
    mutex_test_stage = 0;
    for (size_t i = 0; i < 2; i++) {
        struct proc *p = NULL;
        require(proc_reserve_slot(&p) == 0,
                "mutex target reserve process");
        require(proc_bind_aspace(p, create_test_aspace()) == 0,
                "mutex target bind address space");
        require(proc_prepare_first_run(p, &mutex_test_entry) == 0,
                "mutex target prepare entry");
        require(proc_publish_runnable(p) == 0,
                "mutex target publish process");
        mutex_test_procs[i] = p;
    }
    require(proc_ready_validate() == 0,
            "mutex target initial scheduler invariant");
}
#endif

#if B_TEST_CASE != 7 && B_TEST_CASE != 8 && B_TEST_CASE != 9 && B_TEST_CASE != 10
static void check_scheduler_transitions(struct proc **procs, size_t count)
{
    struct proc *selected = NULL;
    struct proc *old = NULL;
    size_t ready = 0;
    uint64_t irq_flags = arch_irq_save();

    require(proc_schedule_relinquish(&old) == -EAGAIN && old == NULL,
            "scheduler cannot relinquish without a current process");
    require(proc_schedule_dispatch(&selected) == 0 && selected == procs[0],
            "scheduler initial dispatch chooses FIFO head");
    require(proc_current() == procs[0] && procs[0]->state == RUNNING,
            "scheduler publishes unique RUNNING current process");
    require(proc_schedule_dispatch(&selected) == -EBUSY && selected == NULL,
            "scheduler rejects dispatch with current process");

    for (size_t i = 1; i < count; i++) {
        require(proc_schedule_relinquish(&old) == 0 &&
                old == procs[i - 1] && proc_current() == NULL,
                "scheduler changes RUNNING to queued RUNNABLE");
        require(proc_schedule_dispatch(&selected) == 0 &&
                selected == procs[i],
                "scheduler dispatch follows FIFO order");
        require(proc_current() == selected && selected->state == RUNNING,
                "scheduler changes selected RUNNABLE to RUNNING");
        require(proc_ready_validate() == 0,
                "scheduler invariant after round-robin transition");
    }

    require(proc_schedule_relinquish(&old) == 0 && old == procs[count - 1],
            "scheduler requeues last current process");
    require(proc_schedule_dispatch(&selected) == 0 && selected == procs[0],
            "scheduler wraps FIFO order to first process");
    require(proc_schedule_relinquish(&old) == 0 && old == procs[0],
            "scheduler returns first process to ready queue");
    require(proc_current() == NULL && proc_ready_count(&ready) == 0 &&
            ready == count && proc_ready_validate() == 0,
            "scheduler state machine leaves all processes RUNNABLE");
    require(procs[0]->context_switches == 2,
            "scheduler counts first and wrapped dispatches");
    for (size_t i = 1; i < count; i++)
        require(procs[i]->context_switches == 1,
                "scheduler counts each intermediate dispatch");

    arch_irq_restore(irq_flags);
    uart_puts("B scheduler state transitions/FIFO dispatch: OK\n");
}
#endif /* dedicated sleep/mutex/timed-sleep cases */

static void check_proc_runnable(void)
{
    struct proc *procs[3] = { NULL, NULL, NULL };
    struct aspace *aspaces[3] = { NULL, NULL, NULL };
    size_t ready = 99;
    uint64_t free_pages_before = page_free_count();
    unsigned destroyed_before = binding_test_destroy_count;

    require(proc_ready_count(&ready) == 0 && ready == 0,
            "process ready queue starts empty");
    require(proc_ready_validate() == 0,
            "initial process/ready-queue invariant");
    require(proc_publish_runnable(NULL) == -EINVAL,
            "reject null runnable publication");

    for (size_t i = 0; i < 3; i++) {
        require(proc_reserve_slot(&procs[i]) == 0,
                "reserve runnable test process");
        aspaces[i] = create_test_aspace();
        require(proc_bind_aspace(procs[i], aspaces[i]) == 0,
                "bind runnable test address space");
        require(proc_prepare_first_run(procs[i], NULL) == -EINVAL,
                "reject NULL first-run callback");
        require(proc_prepare_first_run(procs[i], &first_run_test_entry) == 0,
                "prepare first-run trampoline/context");
        require(procs[i]->context.ra ==
                    (uint64_t)proc_first_run_entry_address() &&
                procs[i]->context.sp == proc_kstack_top(procs[i]),
                "first-run context uses B trampoline and owned stack top");
        require(proc_publish_runnable(procs[i]) == 0,
                "publish fully constructed process");
    }

    require(proc_current() == NULL,
            "runnable publication does not fabricate current process");
    require(proc_ready_count(&ready) == 0 && ready == 3,
            "three processes are queued");
    require(proc_ready_validate() == 0,
            "three RUNNABLE PCBs match ready queue");
    require(proc_publish_runnable(procs[0]) == -EBUSY,
            "reject duplicate process publication");

    procs[1]->state = RUNNING;
    require(proc_ready_validate() == -ECORRUPT,
            "detect RUNNING process left in ready queue");
    procs[1]->state = RUNNABLE;
    uint64_t saved_sp = procs[1]->context.sp;
    procs[1]->context.sp = saved_sp + 8;
    require(proc_ready_validate() == -ECORRUPT,
            "detect invalid context on RUNNABLE process");
    procs[1]->context.sp = saved_sp;
    require(proc_ready_validate() == 0,
            "ready invariant restored after test mutation");

    require(proc_unpublish_runnable(procs[1]) == 0,
            "rollback a not-yet-dispatched runnable process");
    require(procs[1]->state == EMBRYO,
            "unpublish restores EMBRYO state");
    require(proc_ready_count(&ready) == 0 && ready == 2,
            "unpublish removes one queue entry");
    require(proc_publish_runnable(procs[1]) == 0,
            "republish process after rollback");
    require(proc_ready_validate() == 0,
            "ready invariant after republish");

    for (size_t i = 0; i < 3; i++)
        require(proc_unpublish_runnable(procs[i]) == 0,
                "unpublish before resource rollback");
    require(proc_ready_count(&ready) == 0 && ready == 0,
            "ready queue drained after rollback");
    require(proc_ready_validate() == 0,
            "final process/ready-queue invariant");

    for (size_t i = 0; i < 3; i++) {
        require(proc_unbind_aspace(procs[i]) == 0,
                "unbind test address space");
        proc_release_slot(procs[i]);
    }
    require(binding_test_destroy_count == destroyed_before + 3,
            "all runnable test address spaces destroyed exactly once");
    require(page_free_count() == free_pages_before,
            "all runnable test kernel stacks returned");
    uart_puts("B proc RUNNABLE publication/queue invariant tests: OK\n");
}

#if B_TEST_CASE != 7 && B_TEST_CASE != 8 && B_TEST_CASE != 9 && B_TEST_CASE != 10
static void check_scheduler_state_machine(void)
{
    struct proc *procs[3] = { NULL, NULL, NULL };

    for (size_t i = 0; i < 3; i++) {
        require(proc_reserve_slot(&procs[i]) == 0,
                "reserve scheduler state-machine process");
        struct aspace *as = create_test_aspace();
        require(proc_bind_aspace(procs[i], as) == 0,
                "bind scheduler state-machine address space");
        require(proc_prepare_first_run(procs[i], &first_run_test_entry) == 0,
                "prepare scheduler first-run context");
        require(proc_publish_runnable(procs[i]) == 0,
                "publish scheduler state-machine process");
#if B_TEST_CASE == 6
        scheduler_test_procs[i] = procs[i];
#endif
    }

    check_scheduler_transitions(procs, 3);

#if B_TEST_CASE == 6
    /*
     * The state-machine test leaves the ready queue rotated:
     * procs[1] -> procs[2] -> procs[0].
     * Align the execution trace with the actual FIFO queue order.
     */
    scheduler_test_procs[0] = procs[1];
    scheduler_test_procs[1] = procs[2];
    scheduler_test_procs[2] = procs[0];
#endif
}
#endif /* dedicated sleep/mutex/timed-sleep cases */

static struct proc runqueue_test_procs[NPROC + 8];
static struct runqueue runqueue_test_queue;

static void check_runqueue(void)
{
    struct proc *selected = NULL;
    size_t count = 0;
    const size_t rr_order[] = {0, 1, 2, 0, 1, 2};

    for (size_t i = 0; i < NPROC + 8; i++) {
        runqueue_test_procs[i].pid = (pid_t)(1000 + i);
        runqueue_test_procs[i].state = RUNNABLE;
    }

    require(runqueue_init(&runqueue_test_queue) == 0,
            "runqueue initialization");
    require(runqueue_pop(&runqueue_test_queue, &selected) == -EAGAIN &&
            selected == NULL, "runqueue empty pop");

    for (size_t i = 0; i < 3; i++)
        require(runqueue_push(&runqueue_test_queue,
                              &runqueue_test_procs[i]) == 0,
                "runqueue initial FIFO enqueue");
    require(runqueue_push(&runqueue_test_queue,
                          &runqueue_test_procs[0]) == -EEXIST,
            "runqueue duplicate rejection");

    for (size_t i = 0; i < sizeof(rr_order) / sizeof(rr_order[0]); i++) {
        require(runqueue_pop(&runqueue_test_queue, &selected) == 0 &&
                selected == &runqueue_test_procs[rr_order[i]],
                "runqueue RR FIFO selection");
        selected->state = RUNNING;
        require(runqueue_push(&runqueue_test_queue, selected) == -EINVAL,
                "runqueue rejects RUNNING process");
        selected->state = RUNNABLE;
        require(runqueue_push(&runqueue_test_queue, selected) == 0,
                "runqueue requeues at tail");
    }

    require(runqueue_remove(&runqueue_test_queue,
                            &runqueue_test_procs[1]) == 0,
            "runqueue removes a selected waiter");
    require(runqueue_count(&runqueue_test_queue, &count) == 0 && count == 2,
            "runqueue count after removal");
    require(runqueue_validate(&runqueue_test_queue) == 0,
            "runqueue invariant after removal");

    require(runqueue_init(&runqueue_test_queue) == 0,
            "runqueue wraparound reinitialization");
    for (size_t i = 0; i < NPROC; i++)
        require(runqueue_push(&runqueue_test_queue,
                              &runqueue_test_procs[i]) == 0,
                "runqueue fill");
    require(runqueue_push(&runqueue_test_queue,
                          &runqueue_test_procs[NPROC]) == -EAGAIN,
            "runqueue full rejection");
    for (size_t i = 0; i < 8; i++)
        require(runqueue_pop(&runqueue_test_queue, &selected) == 0 &&
                selected == &runqueue_test_procs[i],
                "runqueue pre-wrap FIFO");
    for (size_t i = 0; i < 8; i++)
        require(runqueue_push(&runqueue_test_queue,
                              &runqueue_test_procs[NPROC + i]) == 0,
                "runqueue wrapped enqueue");
    for (size_t i = 8; i < NPROC; i++)
        require(runqueue_pop(&runqueue_test_queue, &selected) == 0 &&
                selected == &runqueue_test_procs[i],
                "runqueue wrapped old entries");
    for (size_t i = 0; i < 8; i++)
        require(runqueue_pop(&runqueue_test_queue, &selected) == 0 &&
                selected == &runqueue_test_procs[NPROC + i],
                "runqueue wrapped new entries");
    require(runqueue_count(&runqueue_test_queue, &count) == 0 && count == 0,
            "runqueue drained after wraparound");
    require(runqueue_validate(&runqueue_test_queue) == 0,
            "runqueue final invariant");
    uart_puts("B runqueue FIFO/RR policy tests: OK\n");
}

static void check_syscalls(void)
{
    struct trapframe tf;
    check_dispatch_result(&tf, 0, (uint64_t)(int64_t)-ENOSYS,
                          "zero syscall number");
    check_dispatch_result(&tf, 23, (uint64_t)(int64_t)-ENOSYS,
                          "out-of-range syscall number");
    check_dispatch_result(&tf, UINT64_MAX, (uint64_t)(int64_t)-ENOSYS,
                          "large unknown syscall number");

    for (uint64_t nr = SYS_FORK; nr <= SYS_FSSTAT; nr++) {
        if (nr == SYS_EXIT || nr == SYS_FORK || nr == SYS_WAIT ||
            nr == SYS_PS || nr == SYS_SLEEP || nr == SYS_GETPID || nr == SYS_UPTIME)
            continue;
        check_dispatch_result(&tf, nr, (uint64_t)(int64_t)-ENOSYS,
                              "unimplemented syscall result/register preservation");
    }

    check_dispatch_result(&tf, SYS_PS, (uint64_t)(int64_t)-EINVAL, "ps without current");
    fill_trapframe(&tf, SYS_SLEEP);
    tf.a0 = 0;
    syscall_dispatch(&tf);
    require(tf.a0 == 0, "zero sleep dispatch");
    check_dispatch_result(&tf, SYS_FORK, (uint64_t)(int64_t)-EINVAL,
                          "fork rejects missing current process");
    check_dispatch_result(&tf, SYS_WAIT, (uint64_t)(int64_t)-EINVAL,
                          "wait rejects pre-scheduler call");
    check_dispatch_result(&tf, SYS_GETPID, (uint64_t)(int64_t)-EAGAIN,
                          "getpid without current process");
    proc_tick(false);
    proc_tick(false);
    proc_tick(false);
    check_dispatch_result(&tf, SYS_UPTIME, 3, "uptime dispatch");
    uart_puts("B syscall return/register-preservation tests: OK\n");
}

void kernel_main(uint64_t hart_id, uint64_t dtb)
{
    require(hart_id == 0, "B tests require hart 0");
    uint64_t sources;
    __asm__ volatile("csrr %0, sie" : "=r"(sources) : : "memory");
    require(sources == 0, "B tests require sie=0 before trap exists");
    page_init(dtb);
    check_locks();
    check_processes();
    check_proc_runnable();
    check_runqueue();
    check_syscalls();
#if B_TEST_CASE == 7
    prepare_sleep_test();
#elif B_TEST_CASE == 8
    prepare_mutex_test();
#elif B_TEST_CASE == 9
    prepare_timed_sleep_test();
#elif B_TEST_CASE == 10
    prepare_exit_test();
#else
    check_scheduler_state_machine();
#endif

#if B_TEST_CASE == 1
    struct spinlock a;
    spin_init(&a, "recursive");
    spin_lock(&a);
    spin_lock(&a); /* Expected PANIC: spin_lock: recursive lock */
#elif B_TEST_CASE == 2
    struct spinlock a;
    spin_init(&a, "unheld");
    spin_unlock(&a); /* Expected PANIC: underflow/unheld lock */
#elif B_TEST_CASE == 3
    struct trapframe tf;
    test_zero(&tf, sizeof(tf));
    tf.a7 = SYS_EXIT;
    syscall_dispatch(&tf); /* Expected: scheduler not started. */
#elif B_TEST_CASE == 4
    struct spinlock a, b;
    spin_init(&a, "irq-enable-lock");
    spin_init(&b, "irq-enable-nested");
    spin_lock(&a);
    arch_irq_restore(ARCH_SSTATUS_SIE);
    spin_lock(&b); /* Expected PANIC: SIE was enabled inside a critical section. */
#elif B_TEST_CASE == 5
    struct spinlock a;
    spin_init(&a, "irq-enable-unlock");
    spin_lock(&a);
    arch_irq_restore(ARCH_SSTATUS_SIE);
    spin_unlock(&a); /* Expected PANIC: unlock entered with SIE enabled. */
#elif B_TEST_CASE == 6 || B_TEST_CASE == 7 || B_TEST_CASE == 8 || B_TEST_CASE == 9 || B_TEST_CASE == 10
    proc_scheduler_start();
#elif B_TEST_CASE != 0
#error Unsupported B_TEST_CASE
#endif
    uart_puts("B_V01_SELFTEST: PASS\n");
    /* Explicit test halt; not a scheduler or evidence of a running process. */
    for (;;)
        __asm__ volatile("wfi");
}
