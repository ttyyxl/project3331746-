#include <kernel/boot_gate.h>
#include <uapi/errno.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
static char order[16];
static unsigned n;
static int fail, positive, finished;
static int step(char c,int k) { order[n++]=c; return fail==k ? (positive?1:-EIO):0; }
static int begin(const struct boot_config *c) { (void)c; return step('B',1); }
static int configure(const struct boot_config *c) { (void)c; return step('C',2); }
static int storage(const struct boot_config *c) { (void)c; return step('S',3); }
static int init(void) { return step('I',4); }
static void finish(int rc) { finished=rc; order[n++]='F'; }
int main(void)
{
    unsigned cases=0;
    const char *modes[]={"normal","workload","recovery-only"};
    struct boot_gate_ops ops={begin,configure,storage,init,finish};
    for(unsigned m=0;m<3;++m) for(int f=0;f<=4;++f) for(int p=0;p<2;++p) {
        struct boot_config c={0};
        strcpy(c.mode,modes[m]); c.configured=1;
        strcpy(c.run_id,"run"); strcpy(c.boot_id,"boot");
        strcpy(c.scenario,"create"); strcpy(c.journal,"log");
        struct boot_gate g={0};
        n=0; memset(order,0,sizeof order); fail=f; positive=p; finished=123;
        int active_fail=f && !(m==2 && f==4);
        assert(boot_gate_run(&g,&c,&ops)==(active_fail?-EIO:0));
        const char *expected=f==1?"BF":f==2?"BCF":f==3?"BCSF":m==2?"BCSF":f==4?"BCSIF":"BCSI";
        assert(!strcmp(order,expected));
        if(active_fail || m==2) assert(finished==(active_fail?-EIO:0));
        unsigned prior=n;
        assert(boot_gate_run(&g,&c,&ops)==-EBUSY && n==prior);
        ++cases;
    }
    struct boot_config c={0}; struct boot_gate g={0};
    strcpy(c.mode,"invalid"); n=0;
    assert(boot_gate_run(&g,&c,&ops)==-EINVAL && n==1 && order[0]=='F');
    ++cases;
    puts("BOOT_GATE_HOST: 31 cases PASS (policy callbacks only; no real C recovery)");
    assert(cases==31);
}
