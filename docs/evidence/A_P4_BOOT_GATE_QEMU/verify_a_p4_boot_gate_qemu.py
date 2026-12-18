from pathlib import Path
import subprocess,sys,tempfile,json,time,hashlib
root=Path(sys.argv[1]).resolve();repo=Path(sys.argv[2]).resolve()
rev='4e7013baca66a92c45745c49e830def8fbe7302a'
brev='920cc834648ff9974a33814f50551d8a770d53af'
assert subprocess.check_output(['git','-C',str(root),'rev-parse','HEAD']).decode().strip()==rev
assert not subprocess.check_output(['git','-C',str(root),'status','--porcelain','--untracked-files=no']).strip()
run=Path(tempfile.mkdtemp(prefix='boot-gate-qemu-',dir=root.parent));print('Evidence directory:',run,flush=True)
a=run/'a';b=run/'b'
names=['arch/riscv/entry.S','arch/riscv/irq.c','arch/riscv/trampoline.S','kernel/uart.c','kernel/panic.c','drivers/boot_config.c','drivers/trace.c','drivers/trace_codec.c','kernel/boot_gate.c','arch/riscv/kernel.ld']
manifest={}
for p in (root/'include').rglob('*.h'):
 n=p.relative_to(root);dest=a/n;dest.parent.mkdir(parents=True,exist_ok=True);dest.write_bytes(p.read_bytes());manifest['A/'+n.as_posix()]=hashlib.sha256(p.read_bytes()).hexdigest()
for n in names:
 p=a/n;p.parent.mkdir(parents=True,exist_ok=True);p.write_bytes((root/n).read_bytes());manifest['A/'+n]=hashlib.sha256(p.read_bytes()).hexdigest()
for n in ['kernel/workload.c','kernel/workload.h','kernel/workload_a.c','kernel/workload_a.h','include/kernel/proc.h','include/kernel/sync.h']:
 raw=subprocess.check_output(['git','-C',str(repo),'show',brev+':'+n]);p=b/n;p.parent.mkdir(parents=True,exist_ok=True);p.write_bytes(raw);manifest['B/'+n]=hashlib.sha256(raw).hexdigest()
h=run/'probe.c'
h.write_text(r"""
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
""",encoding='utf-8')
kernel=run/'kernel.elf'
cmd=['riscv64-unknown-elf-gcc','-march=rv64ima','-mabi=lp64','-mcmodel=medany','-msmall-data-limit=0','-ffreestanding','-fno-builtin','-fno-stack-protector','-fno-pie','-std=c11','-Wall','-Wextra','-Werror','-O2','-g','-ffunction-sections','-fdata-sections',f'-DTRACE_GIT_COMMIT="{rev}"','-I'+str(b/'include'),'-I'+str(a/'include'),'-I'+str(b/'kernel')]+[str(a/n) for n in names if n.endswith(('.c','.S'))]+[str(b/'kernel/workload.c'),str(b/'kernel/workload_a.c'),str(h),'-nostdlib','-nostartfiles','-static','-no-pie','-Wl,--gc-sections','-Wl,--build-id=none','-Wl,-T,'+str(a/'arch/riscv/kernel.ld'),'-o',str(kernel)]
(run/'build-command.json').write_text(json.dumps(cmd,indent=2))
with (run/'build.log').open('wb') as f: rc=subprocess.run(cmd,stdout=f,stderr=subprocess.STDOUT).returncode
if rc:print((run/'build.log').read_text());raise SystemExit(rc)
with (run/'environment.txt').open('wb') as f:
 for cmd in [['riscv64-unknown-elf-gcc','--version'],['qemu-system-riscv64','--version']]:subprocess.run(cmd,stdout=f,check=True)
base=dict(run_id='gate-qemu',boot_id='ok',mode='workload',scenario='create',journal='log')
cases=[('default',{},True)]
for mode in ['normal','workload','recovery-only']:
 for fail in [False,True]:cases.append((mode+('-fail' if fail else '-ok'),dict(base,mode=mode,boot_id='fail' if fail else 'ok'),True))
cases += [('missing-key',{k:v for k,v in base.items() if k!='journal'},False),('bad-mode',dict(base,mode='bad'),False),('unknown-key',dict(base,unknown='x'),False)]
results=[]
for label,values,valid in cases:
 out=run/label;out.mkdir()
 cmd=['qemu-system-riscv64','-machine','virt','-bios','default','-m','128M','-smp','1','-display','none','-monitor','none','-serial','stdio','-kernel',str(kernel)]
 for key,value in values.items():cmd+=['-fw_cfg','name=opt/litheos/'+key+',string='+value]
 (out/'command.json').write_text(json.dumps(cmd,indent=2))
 with (out/'serial.log').open('wb') as f:
  proc=subprocess.Popen(cmd,stdout=f,stderr=subprocess.STDOUT);passed=False
  try:
   deadline=time.monotonic()+12
   while time.monotonic()<deadline:
    text=(out/'serial.log').read_text(errors='replace')
    if ('BOOT_GATE_QEMU: PASS' if valid else 'GATE_CONFIG: REJECT') in text:passed=True;break
    if 'PANIC' in text or proc.poll() is not None:break
    time.sleep(.05)
  finally:
   if proc.poll() is None:
    proc.terminate()
    try:proc.wait(timeout=2)
    except subprocess.TimeoutExpired:proc.kill();proc.wait()
 if not passed:print(text);raise SystemExit('FAIL: '+label)
 if valid:
  events=[json.loads(line[9:]) for line in text.splitlines() if line.startswith('@@LITHE1 ')]
  assert [e['event'] for e in events]==['BOOT','TRACE_END']
  assert [e['seq'] for e in events]==[1,2] and events[-1]['event_count']==2
  assert events[-1]['success_write_count']==0
 else:assert 'GATE: ' not in text and '@@LITHE1 ' not in text
 results.append(dict(case=label,passed=True,config_accepted=valid));print('PASS:',label,flush=True)
(run/'source-sha256.json').write_text(json.dumps(manifest,indent=2))
(run/'summary.json').write_text(json.dumps(dict(cases=results,kernel_sha256=hashlib.sha256(kernel.read_bytes()).hexdigest(),scope='real fw_cfg/B/gate; no disk, storage and INIT stubs; no C recovery'),indent=2))
print('ALL PASS: 10 QEMU cases, one kernel; production C recovery remains pending')
print('Evidence directory:',run)
