/* Synthetic event inputs only. Link A's real trace encoder and B observer. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "../kernel/workload_a.h"
#include "../kernel/workload.h"
#include <kernel/arch.h>
#include <kernel/trace.h>
#include <uapi/errno.h>
#include <uapi/syscall.h>
static uint64_t irq = ARCH_SSTATUS_SIE;
uint64_t trace_test_status(void) { return irq; }
uint64_t arch_irq_save(void) { uint64_t saved=irq; irq=0; return saved; }
void arch_irq_restore(uint64_t saved) { irq=saved; }
void uart_putc(char ch) { assert(!irq); putchar(ch); }
void uart_puts(const char *s) { while (*s) uart_putc(*s++); }
_Noreturn void panic(const char *s) { fprintf(stderr,"%s\n",s); abort(); }

static unsigned done;
static void finish(int status)
{
    assert(!status && !done++);
    trace_end();
}
static void sample(struct trapframe *tf)
{
    assert(irq==ARCH_SSTATUS_SIE);
    if (b_active_op()==1) {
        uint8_t data[512]={0};
        trace_write_ok_ctx(60,data,TRACE_PHASE_DIRECT_HOME,1);
        tf->a0=3;
    } else {
        assert(b_active_op()==2);
        tf->a0=(uint64_t)-EIO;
    }
}
int main(void)
{
    struct boot_config c={"fixture","host","workload","create","no-log",1};
    assert(b_accept_boot(&c,finish)==1 && b_accept_boot(&c,finish)==-EBUSY);
    trace_begin(c.run_id,c.boot_id,"host-only",0);
    struct trapframe tf={.a7=SYS_WRITE,.a2=3};
    b_observe(&tf,sample);
    assert(tf.a0==3 && trace_write_count()==1);
    b_observe(&tf,sample);
    assert((int64_t)tf.a0==-EIO && trace_write_count()==1);
    b_finish(0);
    b_finish(0);
    assert(done==1 && irq==ARCH_SSTATUS_SIE);
}
