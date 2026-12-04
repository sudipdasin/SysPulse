#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Exercise actual atomic exchange, undo, and ambiguous-state refusal on fixture trees."""
import fcntl, os, pathlib, re, select, shutil, stat, subprocess, sys, tempfile
if os.getuid()!=0:
    print('SKIP: root-only offline transaction fixture');sys.exit(77)
base=pathlib.Path('/var/lib/syspulse-offline-recovery');created=not base.exists()
if created:base.mkdir(mode=0o700)
if base.is_symlink() or base.stat().st_uid!=0 or stat.S_IMODE(base.stat().st_mode)!=0o700:
    print('SKIP: reserved root-only workspace unavailable');sys.exit(77)
w=pathlib.Path(tempfile.mkdtemp(prefix='rollback-fixture-',dir=base));s=w/'source';s.mkdir();checks=0

def check(ok,label):
    global checks
    assert ok,label
    checks+=1;print('PASS:',label,flush=True)

def run(args,consent=''):
    r=subprocess.run([sys.argv[1],*args],input=consent,text=True,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,timeout=90)
    print(r.stdout,flush=True);return r

def stale(args,prompt,change,consent):
    p=subprocess.Popen([sys.argv[1],*args],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.STDOUT)
    try:
        buf=b''
        while prompt not in buf:
            assert select.select([p.stdout],[],[],10)[0],'prompt timeout'
            chunk=os.read(p.stdout.fileno(),4096);assert chunk;buf+=chunk
        change();buf+=p.communicate(consent,timeout=60)[0];print(buf.decode(),flush=True);return p.returncode
    finally:
        if p.poll() is None:p.kill();p.wait()
try:
    for d in ('etc','boot','var','usr'):(s/d).mkdir()
    config=s/'etc/config';config.write_bytes(b'healthy config\n');config.chmod(0o640);os.chown(config,12345,12346);os.setxattr(config,'user.syspulse-test',b'healthy')
    os.link(config,s/'var/link');(s/'usr/link').symlink_to('../etc/config');(s/'boot/fixture').write_bytes(b'synthetic boot artifact')
    os.utime(config,ns=(1700000000123456789,1700000000123456789))
    r=run(['--backup-offline-os-tree',str(w)],'BACKUP OFFLINE TREE\n');check(r.returncode==0,'actual healthy backup');digest=re.findall(r'Tree SHA256: ([0-9a-f]{64})',r.stdout)[-1];backup=next(w.glob('backup-*'))
    config.unlink();(s/'var/link').write_bytes(b'broken config\n');(s/'etc/new-bad').write_bytes(b'bad update');original_inode=s.stat().st_ino
    apply=['--apply-offline-os-rollback',str(w),backup.name,digest]
    check(run(apply,'CANCEL\n').returncode==2 and not list(w.glob('rollback-*')),'cancel no transaction')
    check(run([*apply[:-1],'0'*64],'APPLY OFFLINE ROLLBACK\n').returncode==2,'wrong independent hash')
    check(run(['--apply-offline-os-rollback','/',backup.name,digest],'APPLY OFFLINE ROLLBACK\n').returncode==2,'live root refusal')
    check(run(['--apply-offline-os-rollback',str(w),'../source',digest],'APPLY OFFLINE ROLLBACK\n').returncode==2,'archive traversal refusal')
    fd=os.open(w,os.O_DIRECTORY|os.O_RDONLY)
    try:
        fcntl.flock(fd,fcntl.LOCK_EX|fcntl.LOCK_NB);check(run(apply,'APPLY OFFLINE ROLLBACK\n').returncode==2,'busy workspace refusal')
    finally:os.close(fd)
    check(stale(apply,b'Type APPLY OFFLINE ROLLBACK: ',lambda:(s/'etc/new-bad').write_bytes(b'changed after review'),b'APPLY OFFLINE ROLLBACK\n')==4 and not list(w.glob('rollback-*')),'stale apply refusal')
    r=run(apply,'APPLY OFFLINE ROLLBACK\n');check(r.returncode==0,'actual atomic OS-tree rollback')
    name=re.search(r'Transaction: (rollback-[0-9a-f]{32})',r.stdout)[1];before=re.search(r'Before SHA256: ([0-9a-f]{64})',r.stdout)[1];tx=w/name;held=tx/'payload';intent=tx/'intent'
    check(intent.read_text()==f'SYSPULSE_OFFLINE_EXCHANGE_V2\nbefore={before}\nafter={digest}\n','durable intent')
    check(s.stat().st_ino!=original_inode and held.stat().st_ino==original_inode,'original directory identity preserved by exchange')
    check(config.read_bytes()==b'healthy config\n' and not(s/'etc/new-bad').exists(),'deleted and modified files restored')
    check(config.stat().st_ino==(s/'var/link').stat().st_ino and os.readlink(s/'usr/link')=='../etc/config','links preserved')
    check(config.stat().st_uid==12345 and config.stat().st_gid==12346 and config.stat().st_mtime_ns==1700000000123456789 and os.getxattr(config,'user.syspulse-test')==b'healthy','ownership xattr timestamps preserved')
    check((held/'etc/new-bad').read_bytes()==b'changed after review' and not(held/'etc/config').exists(),'previous damaged tree intact')
    check((backup/'payload/etc/config').read_bytes()==b'healthy config\n','independent input archive unchanged')
    prechange=tx/'prechange';check((prechange/'etc/new-bad').read_bytes()==b'changed after review' and prechange.stat().st_ino!=original_inode,'separate verified pre-change copy retained')
    inspect=['--inspect-offline-os-rollback',str(w),name,before,digest];undo=['--undo-offline-os-rollback',*inspect[1:]]
    r=run(inspect);check(r.returncode==0 and 'RESTORED ACTIVE' in r.stdout,'read-only state inspection after exchange')
    check(run([*inspect[:-1],'0'*64]).returncode==2,'wrong transaction hash refusal')
    check(run(undo,'CANCEL\n').returncode==2 and config.exists(),'cancel undo')
    os.setxattr(prechange/'etc/new-bad','user.tampered',b'x');check(run(undo,'UNDO OFFLINE ROLLBACK\n').returncode==4 and config.exists(),'tampered pre-change copy blocks undo');os.removexattr(prechange/'etc/new-bad','user.tampered')
    # Metadata-only alteration must cause uncertainty, not another exchange.
    changed=held/'etc/new-bad';os.setxattr(changed,'user.tampered',b'x')
    r=run(inspect);check(r.returncode==4 and 'UNCERTAIN' in r.stdout,'metadata tamper detected')
    check(run(undo,'UNDO OFFLINE ROLLBACK\n').returncode==4 and config.exists(),'tampered undo refused');os.removexattr(changed,'user.tampered')
    check(stale(undo,b'Type UNDO OFFLINE ROLLBACK: ',lambda:os.setxattr(changed,'user.tampered',b'x'),b'UNDO OFFLINE ROLLBACK\n')==4 and config.exists(),'stale undo rejected');os.removexattr(changed,'user.tampered')
    r=run(undo,'UNDO OFFLINE ROLLBACK\n');check(r.returncode==0,'actual atomic undo')
    check(s.stat().st_ino==original_inode and not config.exists() and (s/'etc/new-bad').read_bytes()==b'changed after review','prior original exact directory restored')
    r=run(inspect);check(r.returncode==0 and 'ORIGINAL ACTIVE' in r.stdout,'original-active inspection (also pre-exchange state)')
    check(run(undo,'UNDO OFFLINE ROLLBACK\n').returncode==2,'duplicate undo refusal')
    check((held/'etc/config').read_bytes()==b'healthy config\n','replacement still preserved after undo')
    saved=intent.read_text();intent.write_text('corrupt');check(run(inspect).returncode==2,'corrupt intent refused');intent.write_text(saved)
    print(f'{checks} actual offline rollback assertions passed')
finally:
    shutil.rmtree(w)
    if created:base.rmdir()
