#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
import hashlib, os, pathlib, pwd, re, shutil, subprocess, sys, tempfile
cli=sys.argv[1]
if os.getuid()==0: sys.exit(77)
home=pathlib.Path(pwd.getpwuid(os.getuid()).pw_dir)
cache=home/'.cache';cache.mkdir(mode=0o700,exist_ok=True)
app=pathlib.Path(tempfile.mkdtemp(prefix='syspulse-r150-',dir=cache)); txn=None
n=0
def call(*args): return subprocess.run([cli,'--technology-operation',*map(str,args)],text=True,capture_output=True,timeout=40)
def ck(condition,label):
 global n
 n+=1
 if not condition: raise AssertionError(label)
try:
 source=app/'item.dat';data=b'R150 independent cleaner data\n';source.write_bytes(data);source.chmod(0o600)
 selector='$HOME/.cache/'+app.name+'/item.dat';rule=app/'rule.xml';rule.write_text('<cleaner id="fixture"><option id="cache"><action command="delete" search="file" path="'+selector+'"/></option></cleaner>');digest=hashlib.sha256(data).hexdigest()
 plan=call('cleanerml-plan',rule)
 ck(plan.returncode==0 and 'SHA256: '+digest in plan.stdout and selector in plan.stdout,'digest plan matches independent SHA256')
 ck(data.decode().strip() not in plan.stdout and source.read_bytes()==data,'no content disclosure or mutation')
 ck(call('cleanerml-quarantine',rule,selector,digest,'NO').returncode==2,'explicit confirmation')
 ck(call('cleanerml-quarantine',rule,selector,'0'*64,'APPLY').returncode==2 and source.read_bytes()==data,'wrong hash refused')
 ck(call('cleanerml-quarantine',rule,'$HOME/.cache/other/file',digest,'APPLY').returncode==2,'unreviewed selector refused')
 alias=app/'hardlink';os.link(source,alias);ck(call('cleanerml-quarantine',rule,selector,digest,'APPLY').returncode==2,'hardlink refused');ck('Observed files: 0' in call('cleanerml-plan',rule).stdout,'hardlink excluded from digest plan');alias.unlink()
 result=call('cleanerml-quarantine',rule,selector,digest,'APPLY');ck(result.returncode==0,result.stdout+result.stderr)
 txn=re.search(r'Transaction: ([a-f0-9]{32})',result.stdout).group(1);payload=cache/'.syspulse-quarantine'/txn/'payload'
 ck(not source.exists() and payload.read_bytes()==data,'atomic move readback');ck((payload.parent/'receipt').read_text().endswith(digest+'\n'),'receipt durable')
 source.write_bytes(b'new file');ck(call('cleanerml-restore',rule,selector,digest,txn,'APPLY').returncode==4,'refuse overwrite');ck(source.read_bytes()==b'new file' and payload.read_bytes()==data,'both versions preserved');source.unlink()
 ck(call('cleanerml-restore',rule,selector,'0'*64,txn,'APPLY').returncode==2,'wrong receipt refused');ck(call('cleanerml-restore',rule,selector,digest,txn,'APPLY').returncode==0,'restore');ck(source.read_bytes()==data and not payload.exists(),'independent restore readback')
 ck(call('cleanerml-restore',rule,selector,digest,txn,'APPLY').returncode==2,'replay refused')
 ck(call('restic-local',app,'init','NO').returncode==2,'Restic explicit confirmation');ck(call('restic-local','rclone:remote','snapshots').returncode==2,'no remote');ck(call('recovery-local',app,'ddrescue-copy',digest,'NO').returncode==2,'recovery confirmation');ck(call('recovery-local','/dev','ddrescue-copy',digest,'APPLY').returncode==2,'no physical devices');ck(call('lynis-audit','NO').returncode==2,'audit opt-in')
 # Absent tools are explicit skips rather than fixture successes. Never run real audit in this test.
 if not pathlib.Path('/usr/bin/restic').exists():
  password=app/'password';password.write_text('disposable fixture only\n');password.chmod(0o600);ck(call('restic-local',app,'init','APPLY').returncode==3 and not (app/'repository').exists(),'missing Restic no mutation')
 # Empty private password files must fail before qualification or mutation.
 pw=app/'password';pw.write_bytes(b'');pw.chmod(0o600)
 ck(call('restic-local',app,'init','APPLY').returncode==2 and not (app/'repository').exists(),'empty password refused')
 image=app/'input.img';image.write_bytes(data);image.chmod(0o600)
 for tool,action in [('/usr/bin/ddrescue','ddrescue-copy'),('/usr/sbin/partclone.ext4','partclone-clone')]:
  if not pathlib.Path(tool).exists():ck(call('recovery-local',app,action,digest,'APPLY').returncode==3 and not (app/'output.img').exists(),'missing tool no output')
 if not pathlib.Path('/usr/sbin/lynis').exists():ck(call('lynis-audit','REVIEW').returncode==3,'absent Lynis explicit')
 print(f'{n} live CLI admission and actual cache quarantine/restore assertions passed')
finally:
 if txn and (cache/'.syspulse-quarantine'/txn).exists():shutil.rmtree(cache/'.syspulse-quarantine'/txn)
 shutil.rmtree(app)
