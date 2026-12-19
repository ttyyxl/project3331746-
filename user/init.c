#include <stdbool.h>
#include <stdint.h>

#include <ulib.h>
#include <uapi/errno.h>

_Static_assert(sizeof(void *) == 8, "init requires RV64 pointers");
_Static_assert(sizeof(long) == 8, "init requires LP64");

#define B02_CHILD_COUNT 3
#define B02_PS_CAPACITY (B02_CHILD_COUNT + 1)

/* V1 procinfo_v1 state values from the frozen B-owned process-state mapping. */
#define B09_PROC_STATE_RUNNABLE 2U
#define B09_PROC_STATE_RUNNING 3U
#define B09_PROC_STATE_ZOMBIE 5U

/* BSS must be zeroed by the production ELF loader before main(). */
static volatile uint64_t marker;

/*
 * Production multi-process stress for the B-owned fork/wait/scheduler path.
 * Children first remain CPU-runnable long enough for timer-driven time-slice
 * rotation, then perform staggered timed sleeps before exiting.  The parent
 * checks the process snapshot and reaps children by returned PID rather than
 * assuming a particular exit order.
 */

static bool process_name_is_init(const char name[16])
{
    static const char expected[] = "init";

    for (size_t i = 0; i < sizeof(expected); ++i) {
        if (name[i] != expected[i])
            return false;
    }
    for (size_t i = sizeof(expected); i < 16; ++i) {
        if (name[i] != '\0')
            return false;
    }
    return true;
}

/*
 * B-owned SYS_PS fields must describe a live published process consistently.
 * Scheduler reaping detaches mappings before another user process runs.
 */
static bool valid_process_record(const struct procinfo_v1 *entry)
{
    return entry != NULL &&
           entry->version == UAPI_VERSION &&
           entry->pid > 0 &&
           (entry->state == B09_PROC_STATE_ZOMBIE ? entry->user_bytes == 0 :
            entry->user_bytes != 0 && entry->user_bytes % 4096 == 0) &&
           entry->state >= B09_PROC_STATE_RUNNABLE &&
           entry->state <= B09_PROC_STATE_ZOMBIE &&
           process_name_is_init(entry->name);
}

static bool valid_init_running_record(const struct procinfo_v1 *entry,
                                      pid_t init_pid)
{
    return valid_process_record(entry) &&
           entry->pid == init_pid &&
           entry->ppid == 0 &&
           entry->state == B09_PROC_STATE_RUNNING &&
           entry->context_switches > 0;
}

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
                    valid_process_record(&snapshot[j]) &&
                    snapshot[j].state == B09_PROC_STATE_RUNNING &&
                    snapshot[j].user_ticks > 0 &&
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
            if (!valid_init_running_record(&snapshot[i], parent_pid)) {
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
                !valid_process_record(&snapshot[i]) ||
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
        !valid_init_running_record(&snapshot[0], parent_pid)) {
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

#define B03_PROCESS_CAPACITY 32
#define B03_CHILD_COUNT (B03_PROCESS_CAPACITY - 1)
#define B03_ORPHAN_SLEEP_TICKS 200U
#define B03_ORPHAN_PARENT_SLEEP_TICKS 220U

/*
 * Cleanup for the capacity test. wait() is wait-any, so retain PID
 * association and never assume children exit in creation order.
 */
static bool reap_capacity_children(
    const pid_t children[B03_PROCESS_CAPACITY],
    const bool reaped[B03_PROCESS_CAPACITY],
    size_t child_count)
{
    bool pending[B03_PROCESS_CAPACITY];
    size_t remaining = 0;

    if (child_count > B03_PROCESS_CAPACITY)
        return false;

    for (size_t i = 0; i < B03_PROCESS_CAPACITY; ++i)
        pending[i] = false;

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

        size_t index = child_count;
        for (size_t i = 0; i < child_count; ++i) {
            if (children[i] == waited) {
                index = i;
                break;
            }
        }

        if (index == child_count || !pending[index])
            return false;

        pending[index] = false;
        --remaining;
    }

    return true;
}

/*
 * Fill all 32 process-table entries with INIT and 31 unreaped children.
 * Each child exits as soon as it is scheduled, but this probe does not wait
 * for every child to reach ZOMBIE before testing the overflow fork. Until
 * wait() reaps them, child entries continue to occupy their PCB slots whether
 * RUNNABLE, RUNNING, or ZOMBIE. This verifies U-mode table exhaustion,
 * -EAGAIN, complete wait/reap, and successful creation after capacity returns.
 */
static int run_process_capacity_probe(pid_t parent_pid, pid_t *last_pid)
{
    pid_t children[B03_PROCESS_CAPACITY];
    bool reaped[B03_PROCESS_CAPACITY];
    struct procinfo_v1 snapshot[B03_PROCESS_CAPACITY];
    size_t created_count = 0;
    int failure = 0;

    for (size_t i = 0; i < B03_PROCESS_CAPACITY; ++i) {
        children[i] = 0;
        reaped[i] = false;
    }

    for (int i = 0; i < B03_CHILD_COUNT; ++i) {
        pid_t child = fork();

        if (child < 0) {
            failure = 1;
            goto fail;
        }

        if (child == 0)
            exit(160 + i);

        children[created_count++] = child;
        if (child <= *last_pid) {
            failure = 2;
            goto fail;
        }
        *last_pid = child;
    }

    ssize_t count = ps(snapshot, B03_PROCESS_CAPACITY);
    if (count != B03_PROCESS_CAPACITY) {
        failure = 3;
        goto fail;
    }

    bool found_parent = false;
    bool found_children[B03_CHILD_COUNT];

    for (int i = 0; i < B03_CHILD_COUNT; ++i)
        found_children[i] = false;

    for (ssize_t i = 0; i < count; ++i) {
        if (snapshot[i].version != UAPI_VERSION) {
            failure = 4;
            goto fail;
        }

        if (snapshot[i].pid == parent_pid) {
            if (!valid_init_running_record(&snapshot[i], parent_pid) ||
                found_parent) {
                failure = 5;
                goto fail;
            }
            found_parent = true;
            continue;
        }

        bool matched = false;
        for (int j = 0; j < B03_CHILD_COUNT; ++j) {
            if (snapshot[i].pid != children[j])
                continue;

            if (snapshot[i].ppid != parent_pid ||
                !valid_process_record(&snapshot[i]) ||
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

    for (int i = 0; i < B03_CHILD_COUNT; ++i) {
        if (!found_children[i]) {
            failure = 9;
            goto fail;
        }
    }

    /*
     * Every PCB slot is occupied. If this unexpectedly succeeds, track the
     * extra child too so the failure path can still reap every created child.
     */
    pid_t overflow = fork();
    if (overflow == 0)
        exit(240);
    if (overflow != -(pid_t)EAGAIN) {
        if (overflow > 0)
            children[created_count++] = overflow;
        failure = 10;
        goto fail;
    }

    for (int n = 0; n < B03_CHILD_COUNT; ++n) {
        int status = -1;
        pid_t waited = wait(&status);
        size_t child_index = B03_CHILD_COUNT;

        if (waited <= 0) {
            failure = 11;
            goto fail;
        }

        for (size_t i = 0; i < created_count; ++i) {
            if (children[i] == waited) {
                child_index = i;
                break;
            }
        }

        if (child_index >= B03_CHILD_COUNT || reaped[child_index]) {
            failure = 12;
            goto fail;
        }

        reaped[child_index] = true;
        if (status != 160 + (int)child_index) {
            failure = 13;
            goto fail;
        }
    }

    if (wait(0) != -(pid_t)ECHILD) {
        failure = 14;
        goto fail;
    }

    count = ps(snapshot, B03_PROCESS_CAPACITY);
    if (count != 1 ||
        !valid_init_running_record(&snapshot[0], parent_pid)) {
        failure = 15;
        goto fail;
    }

    /* Reuse a released process-table slot and preserve monotonic PID values. */
    pid_t recovered = fork();
    if (recovered < 0)
        return 16;
    if (recovered == 0)
        exit(220);
    if (recovered <= *last_pid) {
        (void)wait(0);
        return 17;
    }
    *last_pid = recovered;

    int recovered_status = -1;
    if (wait(&recovered_status) != recovered || recovered_status != 220)
        return 18;

    return 0;

fail:
    if (!reap_capacity_children(children, reaped, created_count))
        return 100 + failure;
    return failure;
}

/*
 * Exercise the production orphan path:
 * INIT -> child -> grandchild. The child exits without waiting for its own
 * child, so the grandchild must be adopted and waited for by INIT.
 */
static int run_orphan_reap_probe(pid_t parent_pid)
{
    pid_t child = fork();
    if (child < 0)
        return 1;

    if (child == 0) {
        pid_t grandchild = fork();

        if (grandchild < 0)
            exit(230);

        if (grandchild == 0) {
            if (sleep(B03_ORPHAN_SLEEP_TICKS) < 0)
                exit(231);
            exit(232);
        }

        exit(233);
    }

    int child_status = -1;
    if (wait(&child_status) != child || child_status != 233)
        return 2;

    struct procinfo_v1 snapshot[4];
    ssize_t count = ps(snapshot, 4);
    if (count != 2)
        return 3;

    bool found_parent = false;
    pid_t orphan_pid = 0;

    for (ssize_t i = 0; i < count; ++i) {
        if (snapshot[i].version != UAPI_VERSION)
            return 4;

        if (snapshot[i].pid == parent_pid) {
            if (!valid_init_running_record(&snapshot[i], parent_pid) ||
                found_parent)
                return 5;
            found_parent = true;
        } else if (snapshot[i].ppid == parent_pid && orphan_pid == 0 &&
                   valid_process_record(&snapshot[i])) {
            orphan_pid = snapshot[i].pid;
        } else {
            return 6;
        }
    }

    if (!found_parent || orphan_pid <= child)
        return 7;

    /* The orphan's earlier deadline must expire before INIT resumes. */
    if (sleep(B03_ORPHAN_PARENT_SLEEP_TICKS) < 0)
        return 8;

    if (wait(&child_status) != orphan_pid || child_status != 232 ||
        wait(0) != -ECHILD)
        return 10;
    count = ps(snapshot, 4);
    if (count != 1 ||
        !valid_init_running_record(&snapshot[0], parent_pid))
        return 9;

    return 0;
}

static uint64_t mapped_bytes(pid_t pid)
{
    struct procinfo_v1 rows[4];
    ssize_t count = ps(rows, 4);
    for (ssize_t i = 0; i < count; ++i)
        if (rows[i].pid == pid)
            return rows[i].user_bytes;
    return UINT64_MAX;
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

    /* Validate the production SYS_MEMINFO copyout and allocator counters. */
    struct meminfo_v1 memory;
    if (meminfo(&memory) != 0 || memory.version != UAPI_VERSION ||
        memory.size != sizeof(memory) || memory.total_pages == 0 ||
        memory.free_pages > memory.total_pages ||
        memory.allocated_pages != memory.total_pages - memory.free_pages)
        return 31;
    if (meminfo((struct meminfo_v1 *)(uintptr_t)0x1000) != -(int)EFAULT)
        return 32;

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

    uint64_t base_bytes = mapped_bytes(self);
    if (base_bytes == UINT64_MAX || !base_bytes || base_bytes % 4096 ||
        sbrk(0) != heap_base || mapped_bytes(self) != base_bytes)
        return 36;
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

    if (mapped_bytes(self) != base_bytes + 4096 ||
        sbrk(4080) != heap_base + 16 || mapped_bytes(self) != base_bytes + 4096 ||
        sbrk(1) != heap_base + 4096 || mapped_bytes(self) != base_bytes + 8192 ||
        sbrk(-4081) != heap_base + 4097 || mapped_bytes(self) != base_bytes + 4096)
        return 37;
    old = sbrk(-16);
    if (old != heap_base + 16)
        return 13;
    if (sbrk(-1) != -(int64_t)EINVAL)
        return 14;
    if (sbrk(INT64_MAX) != -(int64_t)ENOMEM)
        return 15;
    if (sbrk(0) != heap_base || mapped_bytes(self) != base_bytes)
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
        if (mapped_bytes(getpid()) != base_bytes + 4096 ||
            sbrk(4096) != heap_base + 16 ||
            mapped_bytes(getpid()) != base_bytes + 8192 ||
            mapped_bytes(self) != base_bytes + 4096)
            exit(43);
        *heap_slot = child_value;
        exit(42);
    }

    /*
     * First wait deliberately targets the RX-only text page.  copyout must
     * fail with EFAULT without consuming the zombie; a second wait succeeds.
     */
    if (wait((int *)(uintptr_t)0x1000) != -(pid_t)EFAULT)
        return 19;

    if (mapped_bytes(child) != 0 || mapped_bytes(self) != base_bytes + 4096)
        return 38;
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

    int capacity_result =
        run_process_capacity_probe(self, &last_child_pid);
    if (capacity_result != 0)
        return 80 + capacity_result;

    struct meminfo_v1 prior, recovered;
    if (meminfo(&prior)) return 39;
    int orphan_result = run_orphan_reap_probe(self);
    if (orphan_result != 0)
        return 120 + orphan_result;
    if (meminfo(&recovered) || recovered.free_pages != prior.free_pages ||
        mapped_bytes(self) != base_bytes + 4096)
        return 40;

    old = sbrk(-16);
    if (old != heap_base + 16 || sbrk(0) != heap_base)
        return 30;

    struct procinfo_v1 entries[4];
    ssize_t count = ps(entries, 4);
    if (count != 1 ||
        !valid_init_running_record(&entries[0], self) || entries[0].user_bytes != base_bytes)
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
#ifdef B_VERIFY
    extern int shell_guest(void);
    if (shell_guest() != 0)
        return 35;
#endif
    return 7;
}
