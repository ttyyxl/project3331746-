
#include <kernel/boot_config.h>
#include <kernel/boot_gate.h>
#include <kernel/trace.h>
#include <kernel/uart.h>
#include <kernel/panic.h>
#include <uapi/errno.h>
#include "workload.h"
#include "workload_a.h"
static struct boot_config c;
static struct boot_gate gate;
static unsigned starts, finishes;
static int result;
static int same(const char *a,const char *b) { while(*a && *a==*b){++a;++b;}return *a==*b; }
static int begin(const struct boot_config *p) {
 trace_begin(p->run_id[0]?p->run_id:"gate-default",p->boot_id[0]?p->boot_id:"boot-default",TRACE_GIT_COMMIT,1);
 uart_puts("GATE: BOOT\n");return 0;
}
static void finish(int rc) {++finishes;result=rc;trace_end();uart_puts("GATE: FINISH\n");}
static int configure(const struct boot_config *p) {
 int rc=b_accept_boot(p,finish);if(rc<0)return rc;
 if(rc>1)return -EIO;
 if(!same(p->mode,"normal") && (!b_scenario() || !same(b_scenario(),p->scenario)))panic("B config mismatch");
 uart_puts("GATE: CONFIGURED\n");return 0;
}
static int storage(const struct boot_config *p) {
 /* Explicit test substitute, NO disk device and NO recovery events. */
 uart_puts("GATE: STORAGE_STUB\n");
 return same(p->boot_id,"fail")?-EIO:0;
}
static int start(void) {if(b_recovery_only())panic("recovery INIT");++starts;uart_puts("GATE: INIT_STUB\n");return 0;}
void kernel_main(unsigned long hart,unsigned long dtb) {
 (void)dtb;if(hart)panic("hart");
 int rc=boot_config_read(&c);
 if(rc){uart_puts("GATE_CONFIG: REJECT\n");goto end;}
 struct boot_gate_ops ops={begin,configure,storage,start,finish};
 rc=boot_gate_run(&gate,&c,&ops);
 if(same(c.scenario,"block-probe")) {
  if(rc!=-ENOTSUP || starts || finishes!=1)panic("legacy gate");
  /* finish is invoked before trace_begin on rejected configuration. The
   * legacy test is intentionally not included; full parser test covers it. */
 } else {
  int fail=same(c.boot_id,"fail"),recovery=same(c.mode,"recovery-only");
  if(rc!=(fail?-EIO:0) || starts!=(unsigned)(!fail&&!recovery) || finishes!=(unsigned)(fail||recovery))panic("gate policy");
  if(finishes && result!=rc)panic("finish result");
  if(boot_gate_run(&gate,&c,&ops)!=-EBUSY)panic("duplicate gate");
  if(!finishes)trace_end();
  uart_puts("BOOT_GATE_QEMU: PASS (real fw_cfg and B; storage/INIT stubs)\n");
 }
end:for(;;)__asm__ volatile("wfi");
}
