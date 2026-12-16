#include <stdbool.h>
#include <stdint.h>

#include <ulib.h>
#include <uapi/errno.h>

_Static_assert(sizeof(void *) == 8, "init requires RV64 pointers");
_Static_assert(sizeof(long) == 8, "init requires LP64");

#define B02_CHILD_COUNT 3
#define B02_PS_CAPACITY (B02_CHILD_COUNT + 1)

/* BSS must be zeroed by the production ELF loader before main(). */
static volatile uint64_t marker;

/*
 * Production multi-process stress for the B-owned fork/wait/scheduler path.
 * Children first remain CPU-runnable long enough for timer-driven time-slice
 * rotation, then perform staggered timed sleeps before exiting.  The parent
 * checks the process snapshot and reaps children by returned PID rather than
 * assuming a particular exit order.
 */

/*
 * Reap all children created by this batch that have not already
 * been collected. wait() is wait-any, so returned PIDs are tracked.
 */
static bool reap_remaining_children(
    const pid_t children[B02_CHILD_COUNT],
    const bool reaped[B02_CHILD_COUNT],
    size_t child_count)
{
    bool pending[B02_CHILD_COUNT] = {false};
    size_t remaining = 0;

    if (child_count > B02_CHILD_COUNT)
        return false;

    for (size_t i = 0; i < child_count; ++i) {
        if (children[i] > 0 && !reaped[i]) {
            pending[i] = true;
            ++remaining;
        }
    }

    while (remaining > 0) {
        pid_t waited = wait(0);

        if (waited <= 0)
            return false;

        int index = -1;

        for (size_t i = 0; i < child_count; ++i) {
            if (children[i] == waited) {
                index = (int)i;
                break;
            }
        }

        if (index < 0 || !pending[index])
            return false;

        pending[index] = false;
        --remaining;
    }

    return true;
}

static int run_process_batch(pid_t parent_pid,
                             volatile uint64_t *heap_slot,
                             uint64_t parent_value,
                             uint64_t child_value,
                             unsigned round,
                             pid_t *last_pid)
{
    pid_t children[B02_CHILD_COUNT] = {0};
    bool reaped[B02_CHILD_COUNT] = {false};
    struct procinfo_v1 snapshot[8];

    size_t created_count = 0;
    int failure = 0;

    for (int i = 0; i < B02_CHILD_COUNT; ++i) {
        const int worker_id = i;
        pid_t child = fork();

        if (child < 0) {
            failure = 1;
            goto fail;
        }

        if (child == 0) {
            pid_t child_pid = getpid();

            if (child_pid <= 0 || child_pid == parent_pid ||
                *heap_slot != parent_value)
                exit(80 + worker_id);

            uint64_t start = uptime();

            volatile uint64_t work =
                UINT64_C(0x9e3779b97f4a7c15) +
                (uint64_t)worker_id;

            while (uptime() - start < 7) {
                for (uint32_t spin = 0; spin < 2048; ++spin)
                    work = (work << 9) ^
                           (work >> 5) ^
                           (uint64_t)spin;
            }

            ssize_t child_count = ps(snapshot, 8);

            if (child_count < 1 || child_count > 8)
                exit(90 + worker_id);

            bool was_preempted = false;

            for (ssize_t j = 0; j < child_count; ++j) {
                if (snapshot[j].pid == child_pid &&
                    snapshot[j].context_switches >= 2)
                    was_preempted = true;
            }

            if (!was_preempted)
                exit(93 + worker_id);

            if (sleep((uint64_t)(2 + worker_id)) < 0)
                exit(84 + worker_id);

            uint64_t private_value =
                child_value ^
                ((uint64_t)round << 32) ^
                (uint64_t)worker_id;

            *heap_slot = private_value;

            if (*heap_slot != private_value)
                exit(88 + worker_id);

            exit(100 + (int)(round * 10U) + worker_id);
        }

        children[i] = child;
        ++created_count;

        if (child <= *last_pid) {
            failure = 2;
            goto fail;
        }

        *last_pid = child;
    }

    /* Verify that the parent and all three children are visible. */
    ssize_t count = ps(snapshot, 8);

    if (count != B02_PS_CAPACITY) {
        failure = 3;
        goto fail;
    }

    bool found_parent = false;
    bool found_children[B02_CHILD_COUNT] = {false};

    for (ssize_t i = 0; i < count; ++i) {
        if (snapshot[i].version != UAPI_VERSION) {
            failure = 4;
            goto fail;
        }

        if (snapshot[i].pid == parent_pid) {
            if (snapshot[i].ppid != 0) {
                failure = 5;
                goto fail;
            }

            found_parent = true;
            continue;
        }

        bool matched = false;

        for (int j = 0; j < B02_CHILD_COUNT; ++j) {
            if (snapshot[i].pid != children[j])
                continue;

            if (snapshot[i].ppid != parent_pid ||
                found_children[j]) {
                failure = 6;
                goto fail;
            }

            found_children[j] = true;
            matched = true;
            break;
        }

        if (!matched) {
            failure = 7;
            goto fail;
        }
    }

    if (!found_parent) {
        failure = 8;
        goto fail;
    }

    for (int i = 0; i < B02_CHILD_COUNT; ++i) {
        if (!found_children[i]) {
            failure = 9;
            goto fail;
        }
    }

    /*
     * wait() returns any child PID. Never assume exit order.
     */
    for (int n = 0; n < B02_CHILD_COUNT; ++n) {
        int status = -1;
        pid_t waited = wait(&status);
        int child_index = -1;

        if (waited <= 0) {
            failure = 10;
            goto fail;
        }

        for (int i = 0; i < B02_CHILD_COUNT; ++i) {
            if (children[i] == waited) {
                child_index = i;
                break;
            }
        }

        if (child_index < 0 || reaped[child_index]) {
            failure = 10;
            goto fail;
        }

        /* The child has already been reaped, even if status is wrong. */
        reaped[child_index] = true;

        int expected_status =
            100 + (int)(round * 10U) + child_index;

        if (status != expected_status) {
            failure = 11;
            goto fail;
        }
    }

    if (wait(0) != -(pid_t)ECHILD) {
        failure = 12;
        goto fail;
    }

    if (*heap_slot != parent_value) {
        failure = 13;
        goto fail;
    }

    count = ps(snapshot, 8);

    if (count != 1 ||
        snapshot[0].version != UAPI_VERSION ||
        snapshot[0].pid != parent_pid) {
        failure = 14;
        goto fail;
    }

    return 0;

fail:
    /*
     * Preserve the original failure code.
     * Cleanup uses wait(NULL), because the ABI has no waitpid().
     */
    if (!reap_remaining_children(
            children, reaped, created_count))
        return 100 + failure;

    return failure;
}

int main(void)
{
    if (marker != 0)
        return 1;

    marker = UINT64_C(0x4c495448);
    if (marker != UINT64_C(0x4c495448))
        return 2;

    pid_t self = getpid();
    if (self <= 0)
        return 3;

    uint64_t before = uptime();
    if (sleep(1) < 0)
        return 4;
    uint64_t after = uptime();
    if (after < before)
        return 5;

    /*
     * Exercise the production SYS_SBRK path backed by A's as_resize_heap().
     * Grow one page, write it, shrink it, and verify invalid boundaries do
     * not mutate the current break.
     */
    int64_t heap_base = sbrk(0);
    if (heap_base <= 0)
        return 10;

    int64_t old = sbrk(16);
    if (old != heap_base)
        return 11;

    volatile uint64_t *heap_slot =
        (volatile uint64_t *)(uintptr_t)old;
    const uint64_t parent_value = UINT64_C(0x504152454e545f31);
    const uint64_t child_value = UINT64_C(0x4348494c445f3031);
    *heap_slot = parent_value;
    if (*heap_slot != parent_value)
        return 12;

    old = sbrk(-16);
    if (old != heap_base + 16)
        return 13;
    if (sbrk(-1) != -(int64_t)EINVAL)
        return 14;
    if (sbrk(INT64_MAX) != -(int64_t)ENOMEM)
        return 15;
    if (sbrk(0) != heap_base)
        return 16;

    /* Recreate a private heap page for the fork-copy isolation check. */
    old = sbrk(16);
    if (old != heap_base)
        return 17;
    heap_slot = (volatile uint64_t *)(uintptr_t)old;
    *heap_slot = parent_value;

    /*
     * The kernel's H2 fork/wait path is already covered by its dedicated
     * probe mode.  This adds the public C wrappers and exercises that same
     * path through the production embedded-INIT boot.
     */
    pid_t child = fork();
    if (child < 0 || child == self)
        return 18;

    if (child == 0) {
        if (getpid() <= 0 || *heap_slot != parent_value)
            exit(41);
        *heap_slot = child_value;
        exit(42);
    }

    /*
     * First wait deliberately targets the RX-only text page.  copyout must
     * fail with EFAULT without consuming the zombie; a second wait succeeds.
     */
    if (wait((int *)(uintptr_t)0x1000) != -(pid_t)EFAULT)
        return 19;

    int status = -1;
    pid_t waited = wait(&status);
    if (waited != child || status != 42)
        return 20;

    /* as_clone must give the child a private copy of the writable heap. */
    if (*heap_slot != parent_value)
        return 21;

    if (wait(0) != -(pid_t)ECHILD)
        return 22;

    old = sbrk(-16);
    if (old != heap_base + 16 || sbrk(0) != heap_base)
        return 23;

    /* Recreate the heap slot and run two concurrent three-child batches. */
    old = sbrk(16);
    if (old != heap_base)
        return 27;
    heap_slot = (volatile uint64_t *)(uintptr_t)old;
    *heap_slot = parent_value;

    pid_t last_child_pid = child;
    int batch_result = run_process_batch(
        self, heap_slot, parent_value, child_value, 0, &last_child_pid);
    if (batch_result != 0)
        return 40 + batch_result;

    batch_result = run_process_batch(
        self, heap_slot, parent_value, child_value, 1, &last_child_pid);
    if (batch_result != 0)
        return 60 + batch_result;

    old = sbrk(-16);
    if (old != heap_base + 16 || sbrk(0) != heap_base)
        return 30;

    struct procinfo_v1 entries[4];
    ssize_t count = ps(entries, 4);
    if (count != 1)
        return 24;

    bool found_self = false;
    for (ssize_t i = 0; i < count; ++i) {
        if (entries[i].version != UAPI_VERSION)
            return 25;
        if (entries[i].pid == self)
            found_self = true;
    }
    if (!found_self)
        return 26;

    /* Keep the established P3-02 boot marker and exit status stable. */
    return 7;
}
