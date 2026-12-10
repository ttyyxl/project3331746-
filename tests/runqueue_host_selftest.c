#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include <kernel/runqueue.h>
#include <uapi/errno.h>

static struct proc processes[NPROC + 8];

static void require(bool condition, const char *message)
{
    if (!condition) {
        fprintf(stderr, "RUNQUEUE_HOST_SELFTEST: FAIL: %s\n", message);
        exit(1);
    }
}

static void init_processes(void)
{
    for (size_t i = 0; i < NPROC + 8; i++) {
        processes[i] = (struct proc){0};
        processes[i].pid = (pid_t)(i + 1);
        processes[i].state = RUNNABLE;
    }
}

static size_t queue_size(struct runqueue *rq)
{
    size_t count = SIZE_MAX;
    require(runqueue_count(rq, &count) == 0, "validated queue count");
    return count;
}

static void check_empty_and_arguments(void)
{
    struct runqueue rq;
    struct proc *out = (struct proc *)(uintptr_t)1;
    size_t count = 123;
    bool contains = true;

    require(runqueue_init(NULL) == -EINVAL, "reject null init");
    require(runqueue_init(&rq) == 0, "initialize empty queue");
    require(runqueue_validate(&rq) == 0, "empty queue invariant");
    require(runqueue_count(&rq, &count) == 0 && count == 0,
            "empty count");
    require(runqueue_pop(&rq, &out) == -EAGAIN && out == NULL,
            "empty pop returns EAGAIN and clears output");
    require(runqueue_push(NULL, &processes[0]) == -EINVAL,
            "reject null queue push");
    require(runqueue_push(&rq, NULL) == -EINVAL, "reject null process push");
    require(runqueue_pop(&rq, NULL) == -EINVAL, "reject null pop output");
    require(runqueue_remove(&rq, NULL) == -EINVAL, "reject null remove process");
    require(runqueue_count(&rq, NULL) == -EINVAL, "reject null count output");
    require(runqueue_contains(&rq, &processes[0], NULL) == -EINVAL,
            "reject null contains output");
    require(runqueue_contains(&rq, NULL, &contains) == -EINVAL,
            "reject null contains process");
    require(runqueue_validate(NULL) == -EINVAL, "reject null validate");
    require(runqueue_remove(&rq, &processes[0]) == -ENOENT,
            "remove absent process");
}

static void check_single_and_state_contract(void)
{
    struct runqueue rq;
    struct proc *out = NULL;
    bool contains = false;

    require(runqueue_init(&rq) == 0, "single init");
    require(runqueue_push(&rq, &processes[0]) == 0, "single push");
    require(queue_size(&rq) == 1, "single count");
    require(runqueue_contains(&rq, &processes[0], &contains) == 0 &&
            contains, "contains queued process");
    require(runqueue_push(&rq, &processes[0]) == -EEXIST,
            "reject duplicate pointer");
    processes[1].pid = processes[0].pid;
    require(runqueue_push(&rq, &processes[1]) == -EEXIST,
            "reject duplicate PID from another PCB pointer");
    processes[1].pid = 2;
    require(queue_size(&rq) == 1, "duplicate does not change count");

    require(runqueue_pop(&rq, &out) == 0 && out == &processes[0],
            "single pop returns process");
    require(out->state == RUNNABLE,
            "queue selection does not mutate process state");
    require(queue_size(&rq) == 0, "single queue empty after pop");

    out->state = RUNNING;
    require(runqueue_push(&rq, out) == -EINVAL,
            "running process cannot be enqueued");
    out->state = EMBRYO;
    require(runqueue_push(&rq, out) == -EINVAL,
            "embryo process cannot be enqueued");
    out->state = RUNNABLE;
    pid_t saved_pid = out->pid;
    out->pid = 0;
    require(runqueue_push(&rq, out) == -EINVAL,
            "zero PID cannot be enqueued");
    out->pid = -1;
    require(runqueue_push(&rq, out) == -EINVAL,
            "negative PID cannot be enqueued");
    out->pid = saved_pid;
    require(runqueue_push(&rq, out) == 0, "runnable process can re-enter");
    require(runqueue_validate(&rq) == 0, "single queue final invariant");
}

static void check_round_robin_order(void)
{
    struct runqueue rq;
    struct proc *out = NULL;
    const size_t expected[] = {0, 1, 2, 0, 1, 2, 0, 1, 2};

    require(runqueue_init(&rq) == 0, "RR init");
    for (size_t i = 0; i < 3; i++)
        require(runqueue_push(&rq, &processes[i]) == 0, "RR initial enqueue");

    for (size_t i = 0; i < sizeof(expected) / sizeof(expected[0]); i++) {
        require(runqueue_pop(&rq, &out) == 0, "RR dequeue");
        require(out == &processes[expected[i]], "RR FIFO selection order");

        /* Model the scheduler's locked RUNNABLE -> RUNNING transition. */
        out->state = RUNNING;
        require(runqueue_push(&rq, out) == -EINVAL,
                "do not enqueue before RUNNING -> RUNNABLE");
        out->state = RUNNABLE;

        /* Model yield/quantum expiry: append the still-runnable task. */
        require(runqueue_push(&rq, out) == 0, "RR requeue at tail");
        require(runqueue_validate(&rq) == 0, "RR invariant after rotation");
    }
}

static void check_remove_positions(void)
{
    struct runqueue rq;
    struct proc *out = NULL;

    require(runqueue_init(&rq) == 0, "remove init");
    for (size_t i = 0; i < 5; i++)
        require(runqueue_push(&rq, &processes[i]) == 0, "remove enqueue");

    require(runqueue_remove(&rq, &processes[0]) == 0, "remove head");
    require(runqueue_remove(&rq, &processes[2]) == 0, "remove middle");
    require(runqueue_remove(&rq, &processes[4]) == 0, "remove tail");
    require(runqueue_remove(&rq, &processes[4]) == -ENOENT,
            "removed process is absent");
    require(queue_size(&rq) == 2, "remove count");

    require(runqueue_pop(&rq, &out) == 0 && out == &processes[1],
            "remove preserves first remaining item");
    require(runqueue_pop(&rq, &out) == 0 && out == &processes[3],
            "remove preserves second remaining item");
    require(runqueue_pop(&rq, &out) == -EAGAIN && out == NULL,
            "remove queue drains");
}

static void check_full_and_wraparound(void)
{
    struct runqueue rq;
    struct proc *out = NULL;

    require(runqueue_init(&rq) == 0, "wrap init");
    for (size_t i = 0; i < NPROC; i++)
        require(runqueue_push(&rq, &processes[i]) == 0,
                "fill fixed-capacity queue");
    require(queue_size(&rq) == NPROC, "full count");
    require(runqueue_push(&rq, &processes[NPROC]) == -EAGAIN,
            "full queue returns EAGAIN");

    for (size_t i = 0; i < 8; i++)
        require(runqueue_pop(&rq, &out) == 0 && out == &processes[i],
                "pop before wraparound");
    for (size_t i = 0; i < 8; i++)
        require(runqueue_push(&rq, &processes[NPROC + i]) == 0,
                "enqueue across ring boundary");

    require(runqueue_remove(&rq, &processes[8]) == 0,
            "remove head after ring wraparound");
    require(runqueue_remove(&rq, &processes[NPROC + 3]) == 0,
            "remove middle of wrapped tail segment");

    for (size_t i = 9; i < NPROC; i++)
        require(runqueue_pop(&rq, &out) == 0 && out == &processes[i],
                "wrapped queue retains old FIFO order");
    for (size_t i = 0; i < 8; i++) {
        if (i == 3)
            continue;
        require(runqueue_pop(&rq, &out) == 0 &&
                out == &processes[NPROC + i],
                "wrapped queue returns new tail entries");
    }
    require(queue_size(&rq) == 0, "wrapped queue drains");
    require(runqueue_validate(&rq) == 0, "wrapped empty invariant");
}

static void check_stale_membership_detection(void)
{
    struct runqueue rq;
    struct proc *out = NULL;
    pid_t original_pid = processes[0].pid;
    enum proc_state original_state = processes[0].state;

    require(runqueue_init(&rq) == 0, "stale init");
    require(runqueue_push(&rq, &processes[0]) == 0, "stale enqueue");

    processes[0].state = RUNNING;
    require(runqueue_validate(&rq) == -ECORRUPT,
            "detect state change while still queued");
    require(runqueue_pop(&rq, &out) == -ECORRUPT && out == NULL,
            "reject pop from stale-state queue");

    processes[0].state = RUNNABLE;
    processes[0].pid = original_pid + 100;
    require(runqueue_validate(&rq) == -ECORRUPT,
            "detect PCB slot PID reuse while stale entry remains");

    processes[0].pid = original_pid;
    require(runqueue_validate(&rq) == 0, "queue valid after restoring PCB");
    require(runqueue_pop(&rq, &out) == 0 && out == &processes[0],
            "pop restored process");

    processes[0].state = original_state;
}

static void check_corrupt_metadata_detection(void)
{
    struct runqueue rq;
    size_t count = 99;

    require(runqueue_init(&rq) == 0, "corruption init");
    rq.head = NPROC;
    require(runqueue_validate(&rq) == -ECORRUPT,
            "detect out-of-range head");
    require(runqueue_count(&rq, &count) == -ECORRUPT && count == 0,
            "count reports corrupt queue and clears output");

    require(runqueue_init(&rq) == 0, "reinitialize after metadata corruption");
    rq.count = NPROC + 1;
    require(runqueue_validate(&rq) == -ECORRUPT,
            "detect out-of-range count");

    require(runqueue_init(&rq) == 0, "restore valid queue");
    rq.entries[3].proc = &processes[3];
    rq.entries[3].pid_snapshot = processes[3].pid;
    require(runqueue_validate(&rq) == -ECORRUPT,
            "detect entry outside active ring");

    require(runqueue_init(&rq) == 0, "duplicate metadata init");
    require(runqueue_push(&rq, &processes[0]) == 0 &&
            runqueue_push(&rq, &processes[1]) == 0,
            "duplicate metadata enqueue");
    rq.entries[1] = rq.entries[0];
    require(runqueue_validate(&rq) == -ECORRUPT,
            "detect duplicate active process entries");
}

int main(void)
{
    init_processes();
    check_empty_and_arguments();
    check_single_and_state_contract();
    check_round_robin_order();
    check_remove_positions();
    check_full_and_wraparound();
    check_stale_membership_detection();
    check_corrupt_metadata_detection();

    puts("RUNQUEUE_HOST_SELFTEST: PASS");
    return 0;
}
