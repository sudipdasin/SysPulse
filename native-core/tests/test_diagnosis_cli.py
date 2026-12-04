# SPDX-License-Identifier: GPL-3.0-or-later
import os, subprocess, sys, fcntl, pwd
from pathlib import Path
binary=sys.argv[1]
def run(*args, input=None):
    return subprocess.run([binary,*args],input=input,text=True,capture_output=True,timeout=90)
r=run('--pointer-diagnosis');assert r.returncode==0 and 'SysPulse intelligent diagnosis' in r.stdout
if os.getuid()==0:
    assert 'Refused: use an ordinary desktop account.' in r.stdout
else:
    assert 'INPUT INVESTIGATION' in r.stdout and 'RECENT CHANGE EVIDENCE' in r.stdout and 'HYPOTHESES AND NEXT TESTS' in r.stdout and 'Coverage limits' in r.stdout and 'Targeted input/GTK journal' in r.stdout and 'Previous boot targeted kernel' in r.stdout
    assert len(r.stdout.encode())<=16000
r=run('--apply-pointer-setting','2','0','8',input='NO\n');assert r.returncode==1 and 'Cancelled; no changes.' in r.stdout
r=run('--apply-pointer-setting','3','0','8',input='APPLY\n');assert r.returncode==2
r=run('--ai-pointer-advice','https://untrusted.example',input='SEND ONLINE\n');assert r.returncode==2
for action in ('--ai-pointer-advice','--ai-system-advice'):
    r=run(action,input='NO\n');assert r.returncode==(2 if os.getuid()==0 else 1)
    if os.getuid()!=0: assert 'Cancelled; no AI request sent.' in r.stdout
r=run('--diagnosis-wizard',input='NO\n');assert r.returncode!=0 and ('No repair attempted' in r.stdout or 'Cancelled; no changes.' in r.stdout or 'Refused' in r.stderr)
r=run('--research-pointer',input='NO\n');assert r.returncode!=0 and (os.getuid()==0 or 'Cancelled; no research request sent.' in r.stdout)
# Only use a disposable account. Never overwrite an actual user lock.
if os.getuid()!=0 and Path(pwd.getpwuid(os.getuid()).pw_dir).name.startswith('sp41home'):
    lock=Path(pwd.getpwuid(os.getuid()).pw_dir)/'.syspulse-pointer-repair.lock'
    fd=os.open(lock,os.O_CREAT|os.O_RDWR|os.O_NOFOLLOW,0o600)
    try:
        fcntl.flock(fd,fcntl.LOCK_EX|fcntl.LOCK_NB)
        r=run('--apply-pointer-setting','2','0','8',input='APPLY\n');assert r.returncode==1 and 'another repair is active' in r.stdout
    finally: os.close(fd)
print('PASS: actual bounded diagnostic CLI, repair cancellation, invalid repair/model refusal, online AI consent cancellation (no requests or writes)')
