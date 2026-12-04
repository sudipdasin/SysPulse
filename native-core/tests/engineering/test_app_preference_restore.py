#!/usr/bin/env python3
"""Destructive fixture test: run only as a newly created disposable ordinary account."""
import fcntl, os, pwd, subprocess, sys
from pathlib import Path
home=Path(pwd.getpwuid(os.getuid()).pw_dir)
assert os.getuid()!=0 and len(sys.argv)==3 and home==Path(sys.argv[2])
assert home.name.startswith('sp70test-') and (home/'.syspulse-test-fixture').read_text()=='DISPOSABLE\n'
cli=sys.argv[1]; a=home/'.syspulse-native-appearance'; s=home/'.syspulse-native-scale'; journal=home/'.syspulse-package-recovery-v1'; backups=home/'.syspulse-backups'
assert not any(p.exists() for p in (a,s,journal,backups))
n=0
def check(ok,label):
 global n
 assert ok,label
 n+=1
 print('PASS',label,flush=True)
def write(p,text):
 p.write_text(text);p.chmod(0o600)
def call(*args,answer=''):
 return subprocess.run([cli,*map(str,args)],input=answer,text=True,capture_output=True,timeout=30)
def backup():
 before=set(backups.glob('app-*'))
 result=call('--app-backup',answer='BACKUP APP\n')
 check(result.returncode==0,result.stdout+result.stderr)
 paths=set(backups.glob('app-*'))-before
 check(len(paths)==1,'exactly one backup published');return paths.pop()
def restore(snap,kind='appearance',answer='RESTORE PREFERENCE\n'):
 return call('--restore-app-preference',snap,kind,answer=answer)
write(a,'SPUI120\n');write(s,'SPUS1:125\n');write(journal,'old fixture journal\n');snap=backup()
write(a,'SPUI111\n');write(s,'SPUS1:150\n');write(journal,'current fixture journal\n')
before=set(backups.glob('app-*'))
check(restore(snap,answer='NO\n').returncode==2 and a.read_text()=='SPUI111\n' and set(backups.glob('app-*'))==before,'cancellation no mutation')
result=restore(snap);check(result.returncode==0,result.stdout+result.stderr);check(a.read_text()=='SPUI120\n','live preference actually restored');check(s.read_text()=='SPUS1:150\n' and journal.read_text()=='current fixture journal\n','unselected preference and journal unchanged')
new=set(backups.glob('app-*'))-before;check(len(new)==1,'mandatory fresh backup');prior=new.pop();check((prior/'payload'/a.name).read_text()=='SPUI111\n','previous value preserved')
check(restore(snap,'scale').returncode==0 and s.read_text()=='SPUS1:125\n','actual scale restoration')
check(restore(prior).returncode==0 and a.read_text()=='SPUI111\n','restore prior state again')
check(restore(snap,'history').returncode==2,'unsupported replay refused')
lock=os.open(home/'.syspulse-preferences.lock',os.O_RDWR|os.O_NOFOLLOW);fcntl.flock(lock,fcntl.LOCK_EX|fcntl.LOCK_NB)
check(restore(snap).returncode==2 and a.read_text()=='SPUI111\n','writer lock refusal');os.close(lock)
a.unlink();a.symlink_to(journal);check(restore(snap).returncode==2 and a.is_symlink(),'symlink refusal');a.unlink()
check(restore(snap).returncode==0 and a.read_text()=='SPUI120\n','missing preference restored without overwrite')
# Simulate a concurrent external write while exact review is pending.
proc=subprocess.Popen([cli,'--restore-app-preference',str(prior),'appearance'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.STDOUT)
text=b''
while not text.endswith(b'Type RESTORE PREFERENCE: '):
 c=proc.stdout.read(1)
 assert c,'review missing';text+=c
write(a,'SPUI101\n');proc.stdin.write(b'RESTORE PREFERENCE\n');proc.stdin.flush();proc.communicate(timeout=30)
check(proc.returncode!=0 and a.read_text()=='SPUI101\n','stale review rejected')
write(snap/'payload'/a.name,'SPUI111\n');check(restore(snap).returncode==2 and a.read_text()=='SPUI101\n','tampered payload refused')
print(f'{n} actual application preference recovery checks passed')
