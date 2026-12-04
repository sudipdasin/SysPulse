# SPDX-License-Identifier: GPL-3.0-or-later
# Run only in the dedicated ordinary-user disposable fixture account.
import fcntl, os, pwd, subprocess, sys
from pathlib import Path
assert pwd.getpwuid(os.getuid()).pw_name == 'sp48gui'
h=Path.home(); assert h==Path('/tmp/sp41home48gui')
bin=sys.argv[1]; j=h/'.syspulse-pointer-recovery-v1'; t=h/'.syspulse-theme-recovery-v1'; f=h/'fixture-drag'; theme=h/'fixture-theme'; tm=h/'fixture-time'; fail=h/'fail-after-write'; receipt=h/'.syspulse-native-receipts'
checks=0
def check(cond):
 global checks
 checks+=1
 assert cond, f'check {checks}'
def run(*args,answer=None):
 r=subprocess.run([bin,*args],text=True,input=answer,capture_output=True,timeout=25)
 print(args,r.returncode,r.stdout[:900],r.stderr[:300],flush=True)
 return r
def apply(*args,answer='APPLY\n'):return run('--apply-pointer-setting',*args,answer=answer)
def applytheme(old,new,answer='APPLY\n'):return run('--apply-theme-setting',old,new,answer=answer)
def write(path,content):path.write_text(content);path.chmod(0o600)
for x in (j,t,fail):check(not x.exists())
write(f,'8\n');write(tm,'400\n');write(theme,'Adwaita\n')
check(apply('2','8','0').returncode==1 and f.read_text()=='8\n' and not j.exists())
check(applytheme('Adwaita','R48Fixture').returncode==1 and theme.read_text()=='Adwaita\n' and not t.exists())
write(f,'0\n');write(theme,'R48Fixture\n')
check('Review new pointer trial' in run('--review-pointer-setting').stdout)
check(apply('2','0','8',answer='NO\n').returncode==1 and f.read_text()=='0\n' and not j.exists())
# Mutated-but-failed command: intent persists; new process finds reversible state.
fail.touch();r=apply('2','0','8');fail.unlink();check(r.returncode==1 and 'Outcome uncertain' in r.stdout and f.read_text()=='8\n')
check(j.read_text()=='SPRP1 2 0 8\n' and j.stat().st_mode&0o777==0o600)
check('Recover prior pointer trial' in run('--review-pointer-setting').stdout)
# The independent second setting must not overwrite the active recovery record.
write(tm,'0\n');check(apply('0','0','400').returncode==1 and tm.read_text()=='0\n');write(tm,'400\n')
check(run('--keep-pointer-setting',answer='NO\n').returncode==1 and j.exists() and f.read_text()=='8\n')
write(f,'10\n');check('unresolved' in run('--review-pointer-setting').stdout);check(apply('2','8','0').returncode==1 and f.read_text()=='10\n');write(f,'8\n')
# Unsafe journal formats/permissions must not be mistaken for absent records.
original=j.read_text();j.chmod(0o644);check('unavailable or unsafe' in run('--review-pointer-setting').stdout);check(apply('2','8','0').returncode==1);j.chmod(0o600)
write(j,'not a journal\n');check('Malformed' in run('--review-pointer-setting').stdout);check(apply('2','8','0').returncode==1);write(j,original)
other=h/'journal-target';write(other,original);j.unlink();j.symlink_to(other);check('unavailable or unsafe' in run('--review-pointer-setting').stdout);check(apply('2','8','0').returncode==1 and other.read_text()==original);j.unlink();other.unlink()
write(j,original);other=h/'journal-link';os.link(j,other);check('unavailable or unsafe' in run('--review-pointer-setting').stdout);other.unlink()
lock=h/'.syspulse-pointer-repair.lock'
with lock.open('r+') as fd:
 fcntl.flock(fd,fcntl.LOCK_EX|fcntl.LOCK_NB)
 check(apply('2','8','0').returncode==1 and f.read_text()=='8\n')
# Explicit reversal after restart, then a new trial and explicit keep.
check(apply('2','8','0').returncode==0 and f.read_text()=='0\n' and not j.exists())
check('Review new pointer trial' in run('--review-pointer-setting').stdout)
check(apply('2','0','8').returncode==0 and f.read_text()=='8\n')
count=len(list(receipt.glob('receipt-*')));check(run('--keep-pointer-setting',answer='KEEP\n').returncode==0 and f.read_text()=='8\n' and not j.exists());check(len(list(receipt.glob('receipt-*')))==count+1)
# GTK uncertain result, rollback and keep on separate process launches.
check('Review new GTK trial' in run('--review-theme-setting').stdout)
fail.touch();r=applytheme('R48Fixture','Adwaita');fail.unlink();check(r.returncode==1 and 'Outcome uncertain' in r.stdout and theme.read_text()=='Adwaita\n')
check(t.read_text()=='SPRT1 R48Fixture Adwaita\n' and t.stat().st_mode&0o777==0o600)
check('Recover prior GTK trial' in run('--review-theme-setting').stdout)
check(run('--keep-theme-setting',answer='NO\n').returncode==1 and t.exists())
write(theme,'OtherTheme\n');check('unresolved' in run('--review-theme-setting').stdout);check(applytheme('Adwaita','R48Fixture').returncode==1);write(theme,'Adwaita\n')
check(applytheme('Adwaita','R48Fixture').returncode==0 and theme.read_text()=='R48Fixture\n' and not t.exists())
check(applytheme('R48Fixture','Adwaita').returncode==0 and theme.read_text()=='Adwaita\n')
check(run('--keep-theme-setting',answer='KEEP\n').returncode==0 and not t.exists() and theme.read_text()=='Adwaita\n')
check(apply('2','8','0').returncode==1 and f.read_text()=='8\n' and not j.exists())
check(applytheme('Adwaita','R48Fixture').returncode==1 and theme.read_text()=='Adwaita\n' and not t.exists())
check(not j.exists() and not t.exists());print(f'PASS: {checks} actual CLI checks across fresh processes; typed recovery, uncertain write, third-state refusal, lock, symlink/hardlink, permissions, reversal and keep')
# New R93 checks: an existing preimage cannot be replaced by a new plan
# even if the original value has already reappeared. Explicit exact
# reversal retires the old record without invoking the fixture writer.
write(f,'0\n');write(j,'SPRP1 2 0 8\n');check('Original value already present' in run('--review-pointer-setting').stdout)
check(apply('2','0','8').returncode==1 and j.read_text()=='SPRP1 2 0 8\n' and f.read_text()=='0\n')
fail.touch();check(apply('2','8','0').returncode==0 and f.read_text()=='0\n' and not j.exists());fail.unlink()
write(theme,'R48Fixture\n');write(t,'SPRT1 R48Fixture Adwaita\n');check('Original theme already present' in run('--review-theme-setting').stdout)
check(applytheme('R48Fixture','Adwaita').returncode==1 and t.read_text()=='SPRT1 R48Fixture Adwaita\n' and theme.read_text()=='R48Fixture\n')
fail.touch();check(applytheme('Adwaita','R48Fixture').returncode==0 and theme.read_text()=='R48Fixture\n' and not t.exists());fail.unlink()
print(f'PASS: {checks} CLI checks including existing original-value journal refusal and no-write retirement.')
