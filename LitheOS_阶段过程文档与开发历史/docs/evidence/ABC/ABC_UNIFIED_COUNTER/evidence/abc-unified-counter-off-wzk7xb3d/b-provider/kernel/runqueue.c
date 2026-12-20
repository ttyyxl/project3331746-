#include <kernel/runqueue.h>

#include <uapi/errno.h>

/*
 * The queue is intentionally lock-free at this layer: all access must be
 * serialized by the caller's scheduler lock. Keeping policy/data-structure
 * code independent of arch_irq_save(), panic(), and context-switch assembly
 * makes the FIFO policy host-testable and reusable by the real scheduler.
 */

static size_t physical_index(size_t head, size_t logical_index)
{
    return (head + logical_index) % NPROC;
}

int runqueue_validate(const struct runqueue *rq)
{
    if (rq == NULL)
        return -EINVAL;
    if (rq->head >= NPROC || rq->count > NPROC)
        return -ECORRUPT;
    if (rq->count == 0 && rq->head != 0)
        return -ECORRUPT;

    for (size_t i = 0; i < NPROC; i++) {
        bool active = false;
        for (size_t j = 0; j < rq->count; j++) {
            if (physical_index(rq->head, j) == i) {
                active = true;
                break;
            }
        }

        const struct runqueue_entry *entry = &rq->entries[i];
        if (!active) {
            if (entry->proc != NULL || entry->pid_snapshot != 0)
                return -ECORRUPT;
            continue;
        }

        if (entry->proc == NULL || entry->pid_snapshot <= 0 ||
            entry->proc->pid != entry->pid_snapshot ||
            entry->proc->state != RUNNABLE)
            return -ECORRUPT;

        for (size_t j = 0; j < i; j++) {
            const struct runqueue_entry *prior = &rq->entries[j];
            if (prior->proc == NULL)
                continue;
            if (prior->proc == entry->proc ||
                prior->pid_snapshot == entry->pid_snapshot)
                return -ECORRUPT;
        }
    }

    return 0;
}

int runqueue_init(struct runqueue *rq)
{
    if (rq == NULL)
        return -EINVAL;

    for (size_t i = 0; i < NPROC; i++) {
        rq->entries[i].proc = NULL;
        rq->entries[i].pid_snapshot = 0;
    }
    rq->head = 0;
    rq->count = 0;
    return 0;
}

int runqueue_push(struct runqueue *rq, struct proc *p)
{
    int result = runqueue_validate(rq);
    if (result != 0)
        return result;
    if (p == NULL || p->pid <= 0 || p->state != RUNNABLE)
        return -EINVAL;

    for (size_t i = 0; i < rq->count; i++) {
        const struct runqueue_entry *entry =
            &rq->entries[physical_index(rq->head, i)];
        if (entry->proc == p || entry->pid_snapshot == p->pid)
            return -EEXIST;
    }

    if (rq->count == NPROC)
        return -EAGAIN;

    size_t tail = physical_index(rq->head, rq->count);
    if (rq->entries[tail].proc != NULL ||
        rq->entries[tail].pid_snapshot != 0)
        return -ECORRUPT;

    rq->entries[tail].proc = p;
    rq->entries[tail].pid_snapshot = p->pid;
    rq->count++;
    return 0;
}

int runqueue_pop(struct runqueue *rq, struct proc **out)
{
    if (out == NULL)
        return -EINVAL;
    *out = NULL;

    int result = runqueue_validate(rq);
    if (result != 0)
        return result;
    if (rq->count == 0)
        return -EAGAIN;

    struct runqueue_entry *entry = &rq->entries[rq->head];
    *out = entry->proc;
    entry->proc = NULL;
    entry->pid_snapshot = 0;
    rq->head = (rq->head + 1) % NPROC;
    rq->count--;
    if (rq->count == 0)
        rq->head = 0;
    return 0;
}

int runqueue_remove(struct runqueue *rq, struct proc *p)
{
    int result = runqueue_validate(rq);
    if (result != 0)
        return result;
    if (p == NULL)
        return -EINVAL;

    size_t position = rq->count;
    for (size_t i = 0; i < rq->count; i++) {
        const struct runqueue_entry *entry =
            &rq->entries[physical_index(rq->head, i)];
        if (entry->proc == p) {
            position = i;
            break;
        }
    }
    if (position == rq->count)
        return -ENOENT;

    for (size_t i = position; i + 1 < rq->count; i++) {
        size_t dst = physical_index(rq->head, i);
        size_t src = physical_index(rq->head, i + 1);
        rq->entries[dst] = rq->entries[src];
    }

    size_t tail = physical_index(rq->head, rq->count - 1);
    rq->entries[tail].proc = NULL;
    rq->entries[tail].pid_snapshot = 0;
    rq->count--;
    if (rq->count == 0)
        rq->head = 0;
    return 0;
}

int runqueue_count(const struct runqueue *rq, size_t *out)
{
    if (out == NULL)
        return -EINVAL;
    *out = 0;

    int result = runqueue_validate(rq);
    if (result != 0)
        return result;
    *out = rq->count;
    return 0;
}

int runqueue_contains(const struct runqueue *rq, const struct proc *p,
                      bool *out)
{
    if (out == NULL)
        return -EINVAL;
    *out = false;
    if (p == NULL)
        return -EINVAL;

    int result = runqueue_validate(rq);
    if (result != 0)
        return result;

    for (size_t i = 0; i < rq->count; i++) {
        const struct runqueue_entry *entry =
            &rq->entries[physical_index(rq->head, i)];
        if (entry->proc == p) {
            *out = true;
            break;
        }
    }
    return 0;
}
