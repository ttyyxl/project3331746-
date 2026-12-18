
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
    trace_begin("context-host", "boot-1",
                "25f579fb07c5f44dfaba587d97a8d7fac77cd60e", 1);
    for (unsigned i = 0; i < 9; ++i) {
        uint64_t txn = i ? 42 : 0;
        trace_write_ok_ctx(20 + i, sample,
                           (enum trace_write_phase)i, txn);
        assert(status == ARCH_SSTATUS_SIE);
        assert(trace_write_count() == i + 1);
    }
    trace_write_error_ctx(30, -5, TRACE_PHASE_LOG_COMMIT, 42);
    assert(status == ARCH_SSTATUS_SIE && trace_write_count() == 9);
    trace_model_fence();
    assert(status == ARCH_SSTATUS_SIE);
    trace_end();
    assert(status == ARCH_SSTATUS_SIE);
    return 0;
}
