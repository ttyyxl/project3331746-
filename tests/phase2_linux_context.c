/* Linux LP64 only. Provide host pages, IRQ state and alternative stacks.
 * All process, lock, page-table, clone, syscall and uaccess code is real. */
#define _XOPEN_SOURCE 700
#include <ucontext.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <kernel/arch.h>
#include <kernel/proc.h>
#include <kernel/mm.h>
#include <kernel/panic.h>
#include "../kernel/sync_internal.h"


_Static_assert(sizeof(unsigned long) == 8, "requires LP64");
enum { PAGES = 96 };
_Alignas(4096) static unsigned char pool[PAGES][PAGE_SIZE];
static bool allocated[PAGES];
static uint64_t available = PAGES;
static uint64_t sie;

/* SYS_MEMINFO is outside this lifecycle harness; provide deterministic stats. */
void mem_stats(struct meminfo_v1 *out)
{
    if (out == NULL)
        abort();
    *out = (struct meminfo_v1){
        .version = UAPI_VERSION, .size = sizeof(*out),
        .total_pages = PAGES, .free_pages = available,
        .allocated_pages = PAGES - available, .alloc_failures = 0,
    };
}
static ucontext_t scheduler;
static struct context *scheduler_key;
static struct host_task {
    struct context *key;
    pid_t pid;
    ucontext_t saved;
    _Alignas(16) unsigned char stack[65536];
} tasks[NPROC];

_Noreturn void panic(const char *msg)
{
    fprintf(stderr, "PANIC: %s\n", msg);
    exit(90);
}

uint64_t arch_irq_save(void)
{
    uint64_t old = sie;
    sie = 0;
    return old;
}

void arch_irq_restore(uint64_t flags) { sie = flags & ARCH_SSTATUS_SIE; }
void page_init(uint64_t dtb) { (void)dtb; }
uint64_t page_free_count(void) { return available; }

void *page_alloc(void)
{
    spin_assert_schedulable();
    for (unsigned i = 0; i < PAGES; ++i) {
        if (allocated[i]) continue;
        allocated[i] = true;
        --available;
        return memset(pool[i], 0, PAGE_SIZE);
    }
    return NULL;
}

void page_free(void *ptr)
{
    spin_assert_schedulable();
    for (unsigned i = 0; i < PAGES; ++i) {
        if (ptr != pool[i]) continue;
        if (!allocated[i]) panic("duplicate page release");
        allocated[i] = false;
        ++available;
        return;
    }
    panic("foreign page release");
}

/* Assert the lock contract, then call the unmodified merged copyout. */
int __real_copyout(struct aspace *, uint64_t, const void *, size_t);
int __wrap_copyout(struct aspace *as, uint64_t dst, const void *src, size_t len)
{
    spin_assert_schedulable();
    return __real_copyout(as, dst, src, len);
}

void proc_host_idle_wait(void) { panic("unexpected idle in lifecycle"); }

static void init_task(struct host_task *t, struct proc *p)
{
    t->key = &p->context;
    t->pid = p->pid;
    if (getcontext(&t->saved)) panic("getcontext");
    t->saved.uc_stack.ss_sp = t->stack;
    t->saved.uc_stack.ss_size = sizeof(t->stack);
    t->saved.uc_stack.ss_flags = 0;
    t->saved.uc_link = NULL;
    makecontext(&t->saved, (void (*)(void))(uintptr_t)p->context.ra, 0);
}

void arch_context_switch(struct context *old, const struct context *next)
{
    spin_assert_schedulable();
    if (!scheduler_key) scheduler_key = old;
    struct proc *p = proc_current();
    for (unsigned i = 0; i < NPROC; ++i) {
        struct host_task *t = &tasks[i];
        if (old == scheduler_key) {
            if (!p || next != &p->context) panic("bad dispatch");
            if (t->key && t->key != next) continue;
            if (!t->key || t->pid != p->pid) init_task(t, p);
            if (swapcontext(&scheduler, &t->saved)) panic("dispatch failed");
            return;
        }
        if (old != t->key) continue;
        if (p || next != scheduler_key) panic("bad relinquish");
        if (swapcontext(&t->saved, &scheduler)) panic("relinquish failed");
        return;
    }
    panic("unknown host context");
}

_Noreturn void host_finish_lifecycle(void)
{
    spin_assert_schedulable();
    puts("B_HOST_REAL_MM_LIFECYCLE: PASS");
    exit(0);
}

void kernel_main(uint64_t hart, uint64_t dtb);
int main(void) { kernel_main(0, 0); return 1; }
