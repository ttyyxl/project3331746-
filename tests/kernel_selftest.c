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
        if (nr == SYS_EXIT || nr == SYS_GETPID || nr == SYS_UPTIME)
            continue;
        check_dispatch_result(&tf, nr, (uint64_t)(int64_t)-ENOSYS,
                              "unimplemented syscall result/register preservation");
    }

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
    check_scheduler_state_machine();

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
    syscall_dispatch(&tf); /* Expected unavailable-lifecycle diagnostic. */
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
#elif B_TEST_CASE == 6
    proc_scheduler_start();
#elif B_TEST_CASE != 0
#error Unsupported B_TEST_CASE
#endif
    uart_puts("B_V01_SELFTEST: PASS\n");
    /* Explicit test halt; not a scheduler or evidence of a running process. */
    for (;;)
        __asm__ volatile("wfi");
}
