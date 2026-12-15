/* Host-only tests of the real kernel/sync.c implementation.
 * IRQ CSR operations are modelled by tests/host_include/kernel/arch.h.
 * This validates nesting and diagnostics, not RISC-V AMO code generation.
 */
#include <kernel/arch.h>
#include <kernel/panic.h>
#include <kernel/sync.h>

#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t host_sstatus;
static jmp_buf panic_env;
static int panic_armed;
static char panic_message[160];

uint64_t arch_irq_save(void)
{
    uint64_t previous = host_sstatus & ARCH_SSTATUS_SIE;
    host_sstatus &= ~ARCH_SSTATUS_SIE;
    __atomic_signal_fence(__ATOMIC_SEQ_CST);
    return previous;
}

void arch_irq_restore(uint64_t flags)
{
    __atomic_signal_fence(__ATOMIC_SEQ_CST);
    if ((flags & ARCH_SSTATUS_SIE) != 0)
        host_sstatus |= ARCH_SSTATUS_SIE;
    else
        host_sstatus &= ~ARCH_SSTATUS_SIE;
}

_Noreturn void panic(const char *message)
{
    (void)snprintf(panic_message, sizeof(panic_message), "%s",
                   message != NULL ? message : "(null)");
    if (panic_armed)
        longjmp(panic_env, 1);
    (void)fprintf(stderr, "PANIC: %s\n", panic_message);
    exit(90);
}

static void require(int condition, const char *message)
{
    if (!condition) {
        (void)fprintf(stderr, "FAIL: %s\n", message);
        exit(1);
    }
}

static int run_normal(void)
{
    struct spinlock a, b, c;
    spin_init(&a, "a");
    spin_init(&b, "b");
    spin_init(&c, "c");

    host_sstatus = ARCH_SSTATUS_SIE;
    require(!spin_holding(&a), "initial holding false");
    require(host_sstatus == ARCH_SSTATUS_SIE,
            "spin_holding preserves enabled SIE outside a lock");

    spin_lock(&a);
    require(host_sstatus == 0 && spin_holding(&a),
            "outer lock disables SIE and reports held");
    require(!spin_holding(&b), "unheld lock is not reported held");
    spin_lock(&b);
    spin_lock(&c);
    require(host_sstatus == 0 && spin_holding(&a) &&
            spin_holding(&b) && spin_holding(&c),
            "three nested locks remain held with SIE disabled");

    spin_unlock(&c);
    require(host_sstatus == 0 && spin_holding(&a) && spin_holding(&b) &&
            !spin_holding(&c), "inner unlock does not restore SIE");
    spin_unlock(&b);
    require(host_sstatus == 0 && spin_holding(&a) &&
            !spin_holding(&b), "middle unlock does not restore SIE");
    spin_unlock(&a);
    require(host_sstatus == ARCH_SSTATUS_SIE &&
            !spin_holding(&a), "outer unlock restores original enabled SIE");

    host_sstatus = 0;
    spin_lock(&a);
    spin_lock(&b);
    spin_unlock(&b);
    spin_unlock(&a);
    require(host_sstatus == 0,
            "outer unlock preserves originally disabled SIE");

    host_sstatus = 0;
    spin_assert_schedulable();
    require(host_sstatus == 0,
            "scheduler assertion accepts SIE-off and zero lock depth");

    (void)puts("SYNC_HOST_SELFTEST: PASS");
    return 0;
}

static void trigger_panic(const char *mode)
{
    struct spinlock a, b;
    spin_init(&a, "a");
    spin_init(&b, "b");

    if (strcmp(mode, "recursive") == 0) {
        spin_lock(&a);
        spin_lock(&a);
    } else if (strcmp(mode, "unheld") == 0) {
        spin_unlock(&a);
    } else if (strcmp(mode, "null-init") == 0) {
        spin_init(NULL, "null");
    } else if (strcmp(mode, "null-lock") == 0) {
        spin_lock(NULL);
    } else if (strcmp(mode, "null-unlock") == 0) {
        spin_unlock(NULL);
    } else if (strcmp(mode, "null-holding") == 0) {
        (void)spin_holding(NULL);
    } else if (strcmp(mode, "enable-then-lock") == 0) {
        spin_lock(&a);
        arch_irq_restore(ARCH_SSTATUS_SIE);
        spin_lock(&b);
    } else if (strcmp(mode, "enable-then-unlock") == 0) {
        spin_lock(&a);
        arch_irq_restore(ARCH_SSTATUS_SIE);
        spin_unlock(&a);
    } else if (strcmp(mode, "scheduler-sie-enabled") == 0) {
        host_sstatus = ARCH_SSTATUS_SIE;
        spin_assert_schedulable();
    } else if (strcmp(mode, "scheduler-lock-held") == 0) {
        spin_lock(&a);
        spin_assert_schedulable();
    }
}

int main(int argc, char **argv)
{
    if (argc == 1 || strcmp(argv[1], "normal") == 0)
        return run_normal();
    panic_armed = 1;
    if (setjmp(panic_env) == 0) {
        trigger_panic(argv[1]);
        panic_armed = 0;
        (void)fprintf(stderr, "FAIL: panic case returned\n");
        return 1;
    }
    panic_armed = 0;
    (void)printf("PANIC_CASE: %s\n", panic_message);
    return 0;
}
