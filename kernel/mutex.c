#include <kernel/panic.h>
#include <kernel/proc.h>
#include <kernel/sync.h>

/*
 * B's sleeping mutex.  The embedded spinlock protects only the short state
 * transition; a contending process sleeps on the mutex address and therefore
 * does not busy-wait while another process owns it.
 *
 * Contract: mutex objects are initialized before publication, remain alive
 * while locked/waited upon, and are unlocked only by their logical owner.
 * The frozen public struct has no owner field, so ownership diagnostics and
 * recursive-lock detection are intentionally not claimed here.
 */
void mutex_init(struct mutex *m, const char *name)
{
    if (m == NULL)
        panic("mutex_init: null mutex");
    spin_init(&m->lk, name);
    m->locked = 0;
    m->name = name;
}

void mutex_lock(struct mutex *m)
{
    if (m == NULL)
        panic("mutex_lock: null mutex");

    spin_lock(&m->lk);
    while (m->locked != 0)
        proc_sleep(m, &m->lk);
    m->locked = 1;
    spin_unlock(&m->lk);
}

void mutex_unlock(struct mutex *m)
{
    if (m == NULL)
        panic("mutex_unlock: null mutex");

    spin_lock(&m->lk);
    if (m->locked == 0)
        panic("mutex_unlock: mutex is not locked");
    m->locked = 0;
    proc_wakeup(m);
    spin_unlock(&m->lk);
}
