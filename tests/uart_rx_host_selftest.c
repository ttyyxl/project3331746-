#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <kernel/uart_rx.h>
#include <kernel/arch.h>
#include <kernel/proc.h>
#include <kernel/panic.h>
#include <uapi/errno.h>
static uint64_t sie;
static unsigned nesting, sleeps, wakes, pending, supplied, pos, completes;
static unsigned char input[2048];
static struct proc current;
static void *channel;
uint64_t arch_irq_save(void) { uint64_t f=sie; sie=0; return f; }
void arch_irq_restore(uint64_t f) { sie=f; }
_Noreturn void panic(const char *s) { fprintf(stderr,"PANIC: %s\n",s); abort(); }
struct proc *proc_current(void) { return &current; }
void spin_init(struct spinlock *l,const char *n) { l->locked=0;l->name=n; }
void spin_lock(struct spinlock *l) { assert(!sie && !l->locked);l->locked=1;++nesting; }
void spin_unlock(struct spinlock *l) { assert(l->locked && nesting);l->locked=0;--nesting; }
void uart_test_enable(void) { assert(!sie); }
unsigned char uart_test_read(unsigned r) {
 if(r==5)return pos<supplied;
 assert(r==0 && pos<supplied);return input[pos++];
}
uint32_t uart_test_claim(void) { unsigned p=pending;pending=0;return p; }
void uart_test_complete(uint32_t p) { assert(p==10);++completes; }
static void inject(unsigned n) {
 for(unsigned i=0;i<n;++i) input[i]=(unsigned char)i;
 supplied=n;pos=0;pending=10;uart_external_irq();assert(pos==supplied);
}
void proc_wakeup(void *c) { assert(nesting==1 && !sie);channel=c;++wakes; }
void proc_sleep(void *c,struct spinlock *l) {
 assert(nesting==1 && !sie);if(channel)assert(c==channel);
 spin_unlock(l);++sleeps;
 /* First wake is spurious: reader must loop. Second simulates IRQ while
  * condition lock has been atomically released by scheduler. */
 if(sleeps==2)inject(3);
 spin_lock(l);
}
int main(void) {
 unsigned char b[512];
 assert(uart_read(b,1)==-EAGAIN);
 uart_rx_init();
 assert(uart_read(0,0)==0 && uart_read(0,1)==-EINVAL);
 sie=ARCH_SSTATUS_SIE;
 assert(uart_read(b,512)==3 && sleeps==2 && sie==ARCH_SSTATUS_SIE);
 assert(b[0]==0 && b[1]==1 && b[2]==2);
 sie=0;
 for(unsigned round=0;round<4;++round) {
  inject(200);assert(uart_read(b,80)==80);assert(uart_read(b+80,512-80)==120);
  for(unsigned i=0;i<200;++i)assert(b[i]==(unsigned char)i);
 }
 inject(300);assert(uart_rx_dropped()==44);assert(uart_read(b,512)==256);
 for(unsigned i=0;i<256;++i)assert(b[i]==(unsigned char)i);
 uart_external_irq();assert(completes==6 && wakes==6);
 assert(nesting==0 && sie==0);
 puts("UART_RX_HOST: PASS");
}
