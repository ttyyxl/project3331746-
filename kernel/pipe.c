#include <kernel/pipe.h>
#include <kernel/proc.h>
#include <kernel/mm.h>
#include <kernel/panic.h>
#include <uapi/errno.h>

struct pipe {
    struct spinlock lock;
    bool reader, writer;
    size_t head, used, active;
    unsigned char data[PIPE_CAP];
};
_Static_assert(sizeof(struct pipe) <= PAGE_SIZE, "pipe allocation");

int pipe_core_create(struct pipe **out)
{
    if (!out)
        return -EINVAL;
    struct pipe *p = page_alloc();
    *out = p;
    if (!p)
        return -ENOMEM;
    spin_init(&p->lock, "pipe");
    p->reader = p->writer = true;
    p->head = p->used = p->active = 0;
    return 0;
}

/* Sleeping operations retain the page across the condition-lock handoff. */
static void leave(struct pipe *p)
{
    bool free_now = !p->reader && !p->writer && !p->active;
    spin_unlock(&p->lock);
    if (free_now)
        page_free(p);
}

ssize_t pipe_read(struct pipe *p, void *buf, size_t n)
{
    if (!p || (!buf && n) || n > INT64_MAX)
        return -EINVAL;
    if (!n)
        return 0;
    spin_lock(&p->lock);
    p->active++;
    while (!p->used && p->writer && p->reader)
        proc_sleep(&p->reader, &p->lock);
    size_t count = n < p->used ? n : p->used;
    ssize_t result = p->reader ? (ssize_t)count : -EBADF;
    if (p->reader && count) {
        for (size_t i = 0; i < count; i++) {
            ((unsigned char *)buf)[i] = p->data[p->head];
            p->head = (p->head + 1) % PIPE_CAP;
        }
        p->used -= count;
        proc_wakeup(&p->writer);
    }
    p->active--;
    leave(p);
    return result;
}

ssize_t pipe_write(struct pipe *p, const void *buf, size_t n)
{
    if (!p || (!buf && n) || n > INT64_MAX)
        return -EINVAL;
    if (!n)
        return 0;
    spin_lock(&p->lock);
    p->active++;
    size_t done = 0;
    while (done < n) {
        while (p->used == PIPE_CAP && p->reader && p->writer)
            proc_sleep(&p->writer, &p->lock);
        if (!p->reader || !p->writer)
            break;
        while (done < n && p->used < PIPE_CAP) {
            p->data[(p->head + p->used) % PIPE_CAP] =
                ((const unsigned char *)buf)[done++];
            p->used++;
        }
        proc_wakeup(&p->reader);
    }
    ssize_t result = done ? (ssize_t)done : (p->writer ? -EPIPE : -EBADF);
    p->active--;
    leave(p);
    return result;
}

void pipe_end_close(struct pipe *p, bool write_end)
{
    spin_lock(&p->lock);
    bool *end = write_end ? &p->writer : &p->reader;
    if (!*end)
        panic("pipe: duplicate endpoint close");
    *end = false;
    proc_wakeup(&p->writer);
    proc_wakeup(&p->reader);
    leave(p);
}
