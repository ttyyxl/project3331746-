from pathlib import Path
import subprocess,sys,tempfile,json,os,hashlib
root=Path(sys.argv[1]).resolve()
run=Path(tempfile.mkdtemp(prefix='global-traceoff-',dir=root.parent));print('Evidence directory:',run,flush=True)
env=os.environ.copy();env['B_MM_REPO']=str(root)
head=subprocess.check_output(['git','-C',str(root),'rev-parse','HEAD']).decode().strip()
assert head=='3cb9ceb5a55714dcb535ea6c9467f47235827d41'
def execute(cmd,label):
 (run/(label+'-command.json')).write_text(json.dumps(cmd,indent=2)+'\n')
 with (run/(label+'.log')).open('wb') as f:rc=subprocess.run(cmd,cwd=root,env=env,stdout=f,stderr=subprocess.STDOUT).returncode
 if rc:
  print((run/(label+'.log')).read_text(errors='replace')[-8000:]);raise SystemExit('Failed: '+label+'; preserve '+str(run))
 print('PASS:',label,flush=True)
execute(['git','diff','--check'],'whitespace')
# Dedicated output directory prevents Make from reusing a trace-on kernel.
build=run/'kernel'
execute(['make','-B','MODE=phase3','B_A_P4=1','B_FS_V1=1','B_P4_INTEGRATED=1','B_P4_SHELL=1','P4_TRACE=0','BUILD='+str(build),'B_TRACE_REV='+head,'all'],'build')
kernel=build/'kernel.elf';assert kernel.exists()
text=(run/'build.log').read_text();assert '-UCONFIG_BLOCK_TRACE' in text
image=Path(sys.argv[2]).resolve();assert image.is_file()
execute([sys.executable,'-B',str(root/'tests/b49_shell.py'),'--kernel',str(kernel),'--image',str(image),'--out',str(run/'shell'),'--fsck',str(root/'tools/fsck/main.py')],'shell')
for boot in ['first','reboot']:
 text=(run/'shell'/boot/'serial.log').read_text()
 events=[json.loads(l[9:]) for l in text.splitlines() if l.startswith('@@LITHE1 ')]
 assert not any(e['event'] in ['WRITE_OK','WRITE_ERROR','MODEL_FENCE','TX_BEGIN','TX_COMMITTED','TX_CLEAN','TX_ABORT','RECOVERY_BEGIN','RECOVERY_END'] for e in events)
 assert 'KERNEL TRAP' not in text and 'PANIC:' not in text
(run/'candidate.patch').write_bytes(subprocess.check_output(['git','-C',str(root),'diff','--binary']))
(run/'source-sha256.json').write_text(json.dumps({n:hashlib.sha256((root/n).read_bytes()).hexdigest() for n in ['Makefile','mm/kvm.c']},indent=2)+'\n')
(run/'summary.json').write_text(json.dumps(dict(status='PASS',base=head,kernel_sha256=hashlib.sha256(kernel.read_bytes()).hexdigest(),scope='global CONFIG_BLOCK_TRACE undefined; full real Shell two boots/user probe/fsck; boot session outputs remain linked; not silent UART or trace library removal'),indent=2)+'\n')
print('GLOBAL_TRACE_OFF: PASS; no production source commit/push; evidence:',run)
