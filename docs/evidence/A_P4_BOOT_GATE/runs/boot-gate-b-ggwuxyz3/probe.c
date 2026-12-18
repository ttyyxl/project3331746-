
#include <kernel/boot_gate.h>
#include <kernel/trace.h>
#include <uapi/errno.h>
#include "workload.h"
#include "workload_a.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
_Noreturn void panic(const char *message)
{
    fprintf(stderr, "PANIC: %s\n", message);
    abort();
}
static char order[16]; static unsigned n;
static int failure, finished=123;
static struct boot_config parsed;
/* Parser boundary stub: this test validates actual B configuration consumption,
 * not fw_cfg transport. Production boot_config_read has separate QEMU tests. */
int boot_config_read(struct boot_config *out) { *out=parsed;return 0; }
uint64_t trace_write_count(void) { return 0; }
void trace_op_begin(uint64_t id,const char *op,const char *path,uint64_t len)
{ (void)id;(void)op;(void)path;(void)len;assert(0); }
void trace_op_end(uint64_t id,int64_t rc) { (void)id;(void)rc;assert(0); }
static void finish(int rc) { order[n++]='F';finished=rc; }
static int begin(const struct boot_config *c) { assert(c==&parsed);order[n++]='B';return 0; }
static int configure(const struct boot_config *c)
{
 order[n++]='C';
 int rc=b_accept_boot(c,finish);
 return rc<0?rc:rc<=1?0:-EIO;
}
static int storage(const struct boot_config *c)
{
 order[n++]='S';
 if(strcmp(c->mode,"normal")) {
  assert(b_scenario() && !strcmp(b_scenario(),c->scenario));
  assert(b_recovery_only()==!strcmp(c->mode,"recovery-only"));
 }
 return failure?-EIO:0;
}
static int start(void) { assert(!b_recovery_only());order[n++]='I';return 0; }
int main(int argc,char **argv)
{
 assert(argc==3);failure=atoi(argv[2]);
 strcpy(parsed.mode,argv[1]);parsed.configured=1;
 strcpy(parsed.scenario,"create");strcpy(parsed.journal,"log");
 strcpy(parsed.run_id,"gate-b");strcpy(parsed.boot_id,"boot-1");
 struct boot_gate g={0};struct boot_gate_ops ops={begin,configure,storage,start,finish};
 int rc=boot_gate_run(&g,&parsed,&ops);
 assert(rc==(failure?-EIO:0));
 int recovery=!strcmp(parsed.mode,"recovery-only");
 assert(!strcmp(order,failure||recovery?"BCSF":"BCSI"));
 if(failure||recovery)assert(finished==(failure?-EIO:0));
 unsigned prior=n;assert(boot_gate_run(&g,&parsed,&ops)==-EBUSY && n==prior);
 /* B deliberately rejects inferring successful recovery from b_finish(0).
  * A must use a real recovery result adapter; do not remove B's guard. */
 if(recovery&&!failure) { b_finish(0);assert(finished==-ENOSYS); }
 puts("BOOT_GATE_REAL_B: PASS (storage callback only; no C recovery)");
}
