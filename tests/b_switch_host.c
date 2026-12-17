/* Host protocol only. Real B scheduling and IPC, substitute stacks/MM.
 * This binary never links into a guest. */
#include <kernel/proc.h>
#include <kernel/mm.h>
#include "../kernel/proc_internal.h"
#include <stdlib.h>
#include <stdio.h>
#ifdef _WIN32
__declspec(dllimport) void * __stdcall ConvertThreadToFiber(void *);
__declspec(dllimport) void * __stdcall CreateFiber(size_t,void (__stdcall *)(void *),void *);
__declspec(dllimport) void __stdcall SwitchToFiber(void *);
static void *fiber[4];
#else
#include <ucontext.h>
static ucontext_t fiber[4];
static unsigned char stack[4][65536];
#endif
extern void host_set_context_switch_hook(void (*)(struct context *,const struct context *));
extern void host_set_idle_wait_hook(void (*)(void));
extern unsigned host_test_aspace_destroy_count(void);
extern struct aspace *host_test_aspace_create(void);
extern void b_register_init(struct proc *);
extern int b_role(struct proc *);
extern uint64_t b_initial_pages;
static int current;
static bool started[4];

int as_create(struct aspace **out)
{
    *out = host_test_aspace_create();
    return *out ? 0 : -1;
}

#ifdef _WIN32
static void __stdcall enter(void *unused)
{
    (void)unused;
#else
static void enter(void)
{
#endif
    ((void (*)(void))proc_first_run_entry_address())();
    abort();
}

static void switch_to(struct context *old, const struct context *next)
{
    (void)old;
    (void)next;
    struct proc *p = proc_current();
    int n = p ? p->pid : 0;
    if (n < 0 || n > 3 || (p && b_role(p)!=n))
        abort();
    if (n && !started[n]) {
        started[n] = true;
#ifdef _WIN32
        fiber[n] = CreateFiber(65536,enter,NULL);
        if (!fiber[n]) abort();
#else
        if (getcontext(&fiber[n])) abort();
        fiber[n].uc_stack.ss_sp = stack[n];
        fiber[n].uc_stack.ss_size = sizeof(stack[n]);
        fiber[n].uc_link = NULL;
        makecontext(&fiber[n],enter,0);
#endif
    }
    int previous = current;
    current = n;
#ifdef _WIN32
    SwitchToFiber(fiber[n]);
#else
    if (swapcontext(&fiber[previous],&fiber[n])) abort();
#endif
    current = previous;
}

static void initial_entry(struct proc *p)
{
    if (b_role(p)!=1) abort();
    proc_exit(7);
}
static void idle(void)
{
    if (host_test_aspace_destroy_count()!=3 || page_free_count()!=b_initial_pages)
        abort();
    puts("host scheduler returned empty");
    exit(0);
}

int main(void)
{
#ifdef _WIN32
    fiber[0] = ConvertThreadToFiber(NULL);
    if (!fiber[0]) abort();
#endif
    page_init(0);
    proc_init();
    b_initial_pages = page_free_count();
    host_set_context_switch_hook(switch_to);
    host_set_idle_wait_hook(idle);
    struct proc *init;
    struct proc unrelated = {0};
    if (proc_reserve_slot(&init) || proc_bind_aspace(init,host_test_aspace_create()) ||
        proc_prepare_first_run(init,initial_entry) || proc_publish_runnable(init))
        abort();
    b_register_init(init);
    unrelated.pid = init->pid;
    if (b_role(&unrelated)) abort();
    proc_scheduler_start();
}
