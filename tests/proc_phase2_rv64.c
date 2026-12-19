/* Shared LP64 Host and RV64 S-mode test. Wrap only the first U-mode return.
 * B's scheduler, dispatcher and main's MM are unmodified production code. */
#include <kernel/mm.h>
#include <kernel/uaccess.h>
#include <kernel/proc.h>
#include "../kernel/proc_internal.h"
#include <kernel/syscall.h>
#include <kernel/panic.h>
#include <kernel/uart.h>
#include <uapi/errno.h>

enum { DATA = 0x4000, RO = 0x5000, STATUS = DATA + 8, EPC = 0x8004 };
static struct proc *parent;
static volatile unsigned stage;

static void check(bool ok, const char *why)
{
    if (!ok) panic(why);
}

static int64_t invoke(struct proc *p, uint64_t nr, uint64_t arg)
{
    struct trapframe *tf = proc_trapframe(p);
    tf->a7 = nr;
    tf->a0 = arg;
    syscall_dispatch(tf);
    check(tf->epc == EPC, "B changed post-ecall EPC");
    return (int64_t)tf->a0;
}

/* Inject saved-user events to test policy on real stacks, not hardware U IRQ. */
static void quantum(struct proc *p)
{
    uint64_t before = p->user_ticks;
    proc_tick(false);
    check(p->user_ticks == before, "kernel tick charged to user");
    for (unsigned i = 0; i < PROC_TIME_SLICE_TICKS; ++i) {
        proc_user_timer_return(p->trapframe, UINT64_C(1) << 5);
        check(proc_current() == p && p->user_ticks == before + i + 1,
              "user accounting");
        check(p->trapframe->epc == EPC, "timer changed EPC");
    }
    check(proc_current() == p, "resumed wrong context");
}

_Noreturn void __wrap_arch_user_return(struct proc *p)
{
    int32_t data = 0;
    check(p == proc_current() && p->parent == parent &&
          p->kstack != parent->kstack && p->trapframe != parent->trapframe &&
          p->trapframe->epc == EPC && p->trapframe->a0 == 0 &&
          p->trapframe->a1 == 123 && as_satp(p->aspace) != as_satp(parent->aspace),
          "child publication or clone");
    check(!copyin(p->aspace, &data, DATA, sizeof(data)) && data == 71,
          "child memory clone");
    data = 19;
    check(!copyout(p->aspace, DATA, &data, sizeof(data)), "child write");
    if (stage == 1) {
        stage = 2;
        quantum(p);
        check(stage == 3, "parent must block in wait");
        stage = 4;
    }
    (void)invoke(p, SYS_EXIT, (uint64_t)(int64_t)-77);
    panic("exit returned");
}

static _Noreturn void run_parent(struct proc *p)
{
    int32_t data = 71;
    p->trapframe->epc = EPC;
    check(!copyout(p->aspace, DATA, &data, sizeof(data)), "seed parent");
    check(invoke(p, SYS_WAIT, 0) == -ECHILD, "initial ECHILD");
    check(invoke(p, SYS_CLOSE, 0) == -ENOSYS &&
          invoke(p, SYS_DUP, 0) == -ENOSYS, "unavailable C resources");
    check(invoke(p, SYS_GETPID, 0) == p->pid, "getpid");
    check(invoke(p, SYS_UPTIME, 0) == 0, "initial uptime");
    check(invoke(p, SYS_EXEC, 0) == -ENOSYS, "exec boundary");
    check(invoke(p, SYS_SLEEP, 0) == 0, "zero sleep");
    p->trapframe->a1 = NPROC;
    check(invoke(p, SYS_PS, DATA + 128) == 1, "ps copyout");
#ifdef B_USER_BYTES
    struct procinfo_v1 row;
    check(!copyin(p->aspace, &row, DATA + 128, sizeof(row)) &&
          row.user_bytes == 2 * PAGE_SIZE, "two user pages only");
    check(!as_heap_init(p->aspace, RO + PAGE_SIZE), "init test heap");
    check(invoke(p, SYS_SBRK, 1) == RO + PAGE_SIZE &&
          proc_snapshot(&row, 1) == 1 && row.user_bytes == 3 * PAGE_SIZE &&
          invoke(p, SYS_SBRK, (uint64_t)-1) == RO + PAGE_SIZE + 1 &&
          proc_snapshot(&row, 1) == 1 && row.user_bytes == 2 * PAGE_SIZE,
          "one-byte heap growth and shrink");
    uint64_t stable = page_free_count();
    check(invoke(p, SYS_SBRK, (stable + 1) * PAGE_SIZE) == -ENOMEM &&
          proc_snapshot(&row, 1) == 1 && row.user_bytes == 2 * PAGE_SIZE &&
          page_free_count() == stable, "allocation rollback");
#endif
    const uint64_t pages = page_free_count();
    int64_t previous = 0;
    for (unsigned i = 0; i < NPROC + 2; ++i) {
        p->trapframe->a1 = 123;
        int64_t id = invoke(p, SYS_FORK, 99);
        check(id > previous && p->trapframe->a0 == (uint64_t)id, "fork PID");
        previous = id;
        if (!i) {
            stage = 1;
            quantum(p);
            check(stage == 2, "child not scheduled at deadline");
            stage = 3;
            check(invoke(p, SYS_WAIT, RO) == -EFAULT && stage == 4,
                  "blocking wait or read-only retry");
            uint16_t guard = 0xabcd, after = 0;
            check(!copyout(p->aspace, RO - 2, &guard, sizeof(guard)), "guard");
            check(invoke(p, SYS_WAIT, RO - 2) == -EFAULT,
                  "status straddles read-only page");
            check(invoke(p, SYS_WAIT, 0x7000) == -EFAULT, "unmapped retry");
            check(!copyin(p->aspace, &after, RO - 2, sizeof(after)) &&
                  after == guard, "partial status write");
            struct proc *z = proc_lookup_pid((pid_t)id);
            check(z && z->parent == p && z->state == ZOMBIE &&
                  !z->aspace && !z->kstack, "retry lost zombie");
#ifdef B_USER_BYTES
            struct procinfo_v1 pair[2];
            check(proc_snapshot(pair, 2) == 2 && pair[1].pid == id &&
                  !pair[1].user_bytes && pair[0].user_bytes == 2 * PAGE_SIZE,
                  "zombie must have no mapped bytes");
#endif
#ifdef __riscv
            uart_puts("B_RV64_SLICE_POLICY: OK\n");
#endif
        }
        check(invoke(p, SYS_WAIT, i ? 0 : STATUS) == id, "wait child");
        if (!i)
            check(!copyin(p->aspace, &data, STATUS, sizeof(data)) && data == -77,
                  "status copyout");
        check(!copyin(p->aspace, &data, DATA, sizeof(data)) && data == 71,
              "parent memory isolation");
        check(!proc_lookup_pid((pid_t)id) &&
              invoke(p, SYS_WAIT, 0) == -ECHILD && page_free_count() == pages,
              "double wait or page leak");
    }
#ifdef __riscv
    uart_puts("B_RV64_REAL_MM_WAIT: OK\n");
    uart_puts("B_PHASE2_LIFECYCLE: PASS\n");
    for (;;) __asm__ volatile("wfi");
#else
    extern _Noreturn void host_finish_lifecycle(void);
    host_finish_lifecycle();
#endif
}

void kernel_main(uint64_t hart, uint64_t dtb)
{
    struct aspace *as = NULL;
    check(!hart, "expected hart zero");
    page_init(dtb);
    proc_init();
    check(!proc_reserve_slot(&parent) && !as_create(&as) &&
          !as_map_zero(as, DATA, PAGE_SIZE, U_READ | U_WRITE) &&
          !as_map_zero(as, RO, PAGE_SIZE, U_READ) &&
          !proc_bind_aspace(parent, as) &&
          !proc_prepare_first_run(parent, run_parent) &&
          !proc_publish_runnable(parent), "parent setup");
    proc_scheduler_start();
}
