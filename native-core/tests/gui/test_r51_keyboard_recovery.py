import os, subprocess, sys
from pathlib import Path
h=Path.home(); assert h==Path('/tmp/sp51homefixture') and os.getuid()!=0
j=h/'.syspulse-keyboard-recovery-v1'; f=h/'slow'; count=0
for name in ('slow','bounce','sticky'):(h/name).write_text('true\n')
def run(name='keyboard-slow', answer=''):
 r=subprocess.run([sys.argv[1],'--guided-auto-repair',name],input=answer,text=True,capture_output=True,timeout=25);print(name,r.returncode,r.stdout,flush=True);return r
def ck(cond):
 global count
 count+=1;assert cond,count
ck(run(answer='NO\n').returncode==1 and f.read_text()=='true\n' and not j.exists())
ck(run(answer='APPLY\nFAILED\n').returncode==3 and f.read_text()=='true\n' and not j.exists())
ck(run(answer='APPLY\n').returncode==1 and f.read_text()=='false\n' and j.read_text()=='SPRK1 0 1 0\n')
ck(run('keyboard-bounce','APPLY\nKEEP\n').returncode==1 and (h/'bounce').read_text()=='true\n')
ck(run(answer='RESTORE\n').returncode==0 and f.read_text()=='true\n' and not j.exists())
(h/'fail-after').touch();ck(run(answer='APPLY\nFAILED\n').returncode==1 and f.read_text()=='false\n' and j.exists());(h/'fail-after').unlink()
ck(run(answer='RESTORE\n').returncode==0 and f.read_text()=='true\n' and not j.exists())
(h/'fail-before').touch();ck(run(answer='APPLY\n').returncode==1 and f.read_text()=='true\n' and j.exists());(h/'fail-before').unlink()
ck(run(answer='RESTORE\n').returncode==0 and f.read_text()=='true\n' and not j.exists())
ck(run(answer='APPLY\nKEEP\n').returncode==0 and f.read_text()=='false\n' and not j.exists())
ck(run(answer='RESTORE\n').returncode==1 and f.read_text()=='false\n')
f.write_text('true\n');j.write_text('broken\n');j.chmod(0o600);ck(run(answer='APPLY\nKEEP\n').returncode==1 and f.read_text()=='true\n');j.unlink()
for s in ('bounce','sticky'):ck(run('keyboard-'+s,'APPLY\nFAILED\n').returncode==3 and (h/s).read_text()=='true\n' and not j.exists())
print(f'PASS: {count} fresh-process keyboard trial/recovery cases')
