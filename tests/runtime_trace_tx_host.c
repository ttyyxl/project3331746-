
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <kernel/arch.h>
#include <kernel/trace.h>
static uint64_t status;
uint64_t trace_test_status(void) { return status; }
uint64_t arch_irq_save(void)
{
    uint64_t old = status;
    status = 0;
    return old;
}
void arch_irq_restore(uint64_t flags) { status = flags; }
void uart_putc(char c) { assert(status == 0); putchar(c); }
void uart_puts(const char *s) { while (*s) uart_putc(*s++); }
_Noreturn void panic(const char *s)
{
    fprintf(stderr, "PANIC: %s\n", s);
    exit(90);
}
int main(void)
{
    uint8_t sample[512];
    for (unsigned i = 0; i < sizeof sample; ++i)
        sample[i] = (uint8_t)i;
    status = ARCH_SSTATUS_SIE;
    trace_begin("host-runtime", "boot-1",
                "25f579fb07c5f44dfaba587d97a8d7fac77cd60e", 1);
    assert(status == ARCH_SSTATUS_SIE);
    trace_op_begin(1, "write", "/a\"b\\c", 512);
    assert(status == ARCH_SSTATUS_SIE);
    trace_write_ok(20, sample);
    assert(status == ARCH_SSTATUS_SIE);
    assert(trace_write_count() == 1 && status == ARCH_SSTATUS_SIE);
    trace_op_end(1, INT64_MIN);
    assert(status == ARCH_SSTATUS_SIE);
    status = 0;
    trace_model_fence();
    trace_tx_begin(1, 2, 1);
    trace_tx_committed(1);
    trace_tx_clean(1);
    trace_tx_begin(2, 1, 2);
    trace_tx_abort(2, -5);
    trace_recovery_begin(TRACE_COMMIT_VALID);
    trace_recovery_end(0, 0);
    trace_recovery_begin(TRACE_COMMIT_INVALID);
    trace_recovery_end(0, -200);
    trace_end();
    assert(status == 0);
    return 0;
}
