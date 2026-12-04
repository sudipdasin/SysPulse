# SPDX-License-Identifier: GPL-3.0-or-later
import os, pathlib, subprocess, fcntl
home=pathlib.Path.home();assert os.getuid()!=0 and home.name=='sp53home'
exe='/tmp/sp53-extract/usr/bin/syspulse-native-inspect'
package=home/'.syspulse-package-recovery-v1';service=home/'.syspulse-audio-recovery-v1';pointer=home/'.syspulse-pointer-recovery-v1';theme=home/'.syspulse-theme-recovery-v1';keyboard=home/'.syspulse-keyboard-recovery-v1';lock=home/'.syspulse-pointer-repair.lock'
def run(arg,expected):
 p=subprocess.run([exe,arg],input='INSPECT\nREPAIR\nRECOVER\n',text=True,capture_output=True,timeout=20)
 assert p.returncode==1 and expected in p.stdout,(p.returncode,p.stdout,p.stderr)
 print(arg+': '+p.stdout.strip())
def rec(path,data,arg,expected):
 assert not path.exists();path.write_text(data);path.chmod(0o600)
 try:
  run(arg,expected);assert path.read_text()==data
 finally:path.unlink()
rec(package,'SPPK1 '+'a'*64+'\n','--autonomous-repair','package recovery pending')
rec(service,'SPA1 pipewire.service\n','--autonomous-repair-packages','Unresolved recovery')
rec(pointer,'SPRP1 0 5000 400\n','--autonomous-repair-packages','Unresolved recovery')
rec(theme,'SPRT1 Bad Mint-Y\n','--autonomous-repair-packages','Unresolved recovery')
rec(keyboard,'SPRK1 0 1 0\n','--autonomous-repair-packages','Unresolved recovery')
rec(package,'malformed\n','--autonomous-repair','package recovery pending')
sentinel=home/'boundary-sentinel';sentinel.write_text('do not change');package.symlink_to(sentinel)
try:run('--autonomous-repair','package recovery pending');assert sentinel.read_text()=='do not change' and package.is_symlink()
finally:package.unlink();sentinel.unlink()
with lock.open('a+b') as f:
 lock.chmod(0o600);fcntl.flock(f,fcntl.LOCK_EX|fcntl.LOCK_NB);run('--autonomous-repair-packages','private lock unavailable')
print('PASS: 8 actual cross-journal/private-lock refusal cases; records preserved.')
