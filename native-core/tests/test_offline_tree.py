#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Real root-context offline tree recovery; never operate on an actual OS root."""
import os, pathlib, re, stat, struct, subprocess, sys, tempfile, shutil, fcntl, select
if os.getuid() != 0:
    print('SKIP: isolated root context required for numeric ownership test')
    sys.exit(77)
base=pathlib.Path('/var/lib/syspulse-offline-recovery')
created=False
if not base.exists():
    base.mkdir(mode=0o700); created=True
if base.is_symlink() or base.stat().st_uid != 0 or stat.S_IMODE(base.stat().st_mode)!=0o700:
    print('SKIP: reserved recovery workspace unavailable');sys.exit(77)
workspace=pathlib.Path(tempfile.mkdtemp(prefix='fixture-',dir=base)); src=workspace/'source'; src.mkdir()
checks=0

def check(condition, name):
    global checks
    assert condition,name
    checks+=1; print('PASS:',name,flush=True)

def run(args, consent=''):
    result=subprocess.run([sys.argv[1],*args],input=consent,text=True,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,timeout=120)
    print(result.stdout,flush=True)
    return result

try:
    for d in ('etc','usr','var','boot','home','empty'):(src/d).mkdir()
    config=src/'etc'/'configuration'; config.write_bytes(b'synthetic system configuration\0\n');config.chmod(0o640);os.chown(config,12345,12346)
    os.link(config,src/'var'/'hardlink')
    (src/'usr'/'relative-link').symlink_to('../etc/configuration')
    (src/'usr'/'absolute-link').symlink_to('/etc/passwd')
    (src/'boot'/'kernel-fixture').write_bytes(b'not a bootable kernel\0'*2048)
    os.setxattr(config,'user.syspulse-test',b'attribute\0value')
    # Linux POSIX ACL xattr, including a named user and mask; no external utility needed.
    acl=struct.pack('<I',2)+b''.join(struct.pack('<HHI',tag,perm,ident) for tag,perm,ident in [(1,6,0xffffffff),(2,4,12347),(4,4,0xffffffff),(16,4,0xffffffff),(32,0,0xffffffff)])
    os.setxattr(config,'system.posix_acl_access',acl)
    expected_acl=os.getxattr(config,'system.posix_acl_access')
    for p in sorted(src.rglob('*'),key=lambda p:len(p.parts),reverse=True):os.utime(p,ns=(1700000000123456789,1700000000123456789),follow_symlinks=False)
    os.utime(src,ns=(1700000000123456789,1700000000123456789))
    backup_args=['--backup-offline-os-tree',str(workspace)]
    check(run(backup_args,'CANCEL\n').returncode==2,'cancel before mutation')
    check(not list(workspace.glob('backup-*')),'cancel publishes nothing')
    lock=os.open(workspace,os.O_RDONLY|os.O_DIRECTORY)
    try:
        fcntl.flock(lock,fcntl.LOCK_EX|fcntl.LOCK_NB)
        check(run(backup_args,'BACKUP OFFLINE TREE\n').returncode==2,'concurrent operation rejected')
    finally:os.close(lock)
    # Start real review, wait for its prompt, then alter source before exact authorization.
    process=subprocess.Popen([sys.argv[1],*backup_args],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.STDOUT)
    try:
        output=b''
        while b'Type BACKUP OFFLINE TREE: ' not in output:
            assert select.select([process.stdout],[],[],10)[0], 'review prompt timeout'
            chunk=os.read(process.stdout.fileno(),4096);assert chunk;output+=chunk
        (src/'etc'/'changed-after-review').write_text('stale')
        output+=process.communicate(b'BACKUP OFFLINE TREE\n',timeout=20)[0]
        check(process.returncode==4 and not list(workspace.glob('backup-*')),'stale review refuses publication')
    finally:
        if process.poll() is None:process.kill();process.wait()
    (src/'etc'/'changed-after-review').unlink()
    r=run(backup_args,'BACKUP OFFLINE TREE\n');check(r.returncode==0,'actual backup')
    digest=re.findall(r'Tree SHA256: ([0-9a-f]{64})',r.stdout)[-1]; snapshot=next(workspace.glob('backup-*')); payload=snapshot/'payload'
    check((snapshot/'receipt').is_file() and 'sha256='+digest in (snapshot/'receipt').read_text(),'durable backup receipt')
    check((payload/'etc/configuration').read_bytes()==config.read_bytes(),'file contents')
    check((payload/'etc/configuration').stat().st_uid==12345 and (payload/'etc/configuration').stat().st_gid==12346,'numeric ownership')
    check((payload/'etc/configuration').stat().st_ino==(payload/'var/hardlink').stat().st_ino,'hardlink topology')
    check(os.readlink(payload/'usr/absolute-link')=='/etc/passwd','absolute symlink preserved without dereference')
    check(os.readlink(payload/'usr/relative-link')=='../etc/configuration','relative symlink preserved')
    check(os.getxattr(payload/'etc/configuration','user.syspulse-test')==b'attribute\0value','binary xattr preserved')
    check(os.getxattr(payload/'etc/configuration','system.posix_acl_access')==expected_acl,'POSIX ACL preserved')
    check((payload/'etc/configuration').stat().st_mtime_ns==1700000000123456789,'nanosecond timestamp')
    check(stat.S_IMODE((payload/'etc/configuration').stat().st_mode)==stat.S_IMODE(config.stat().st_mode),'permissions')
    restore_args=['--restore-offline-os-tree',str(workspace),snapshot.name,digest]
    check(run([*restore_args[:-1],'0'*64],'RESTORE OFFLINE TREE\n').returncode==2,'wrong independent digest rejected')
    config.unlink(); (src/'var/hardlink').write_bytes(b'changed after backup')
    r=run(restore_args,'RESTORE OFFLINE TREE\n');check(r.returncode==0,'actual recovery after deleted and modified source files')
    restored=next(workspace.glob('restored-*'))/'payload'
    check('sha256='+digest in (restored.parent/'receipt').read_text(),'durable restore receipt')
    check((restored/'etc/configuration').read_bytes()==b'synthetic system configuration\0\n','deleted file recovered')
    check((restored/'etc/configuration').stat().st_ino==(restored/'var/hardlink').stat().st_ino,'restored hardlinks')
    check(os.getxattr(restored/'etc/configuration','system.posix_acl_access')==expected_acl,'restored ACL')
    check(not config.exists() and (src/'var/hardlink').read_bytes()==b'changed after backup','live source untouched during staged restore')
    os.setxattr(payload/'etc/configuration','user.syspulse-test',b'tamper')
    check(run(restore_args,'RESTORE OFFLINE TREE\n').returncode==2,'metadata-only tamper rejected')
    os.setxattr(payload/'etc/configuration','user.syspulse-test',b'attribute\0value')
    (payload/'boot/kernel-fixture').write_bytes(b'tamper')
    check(run(restore_args,'RESTORE OFFLINE TREE\n').returncode==2,'tampered backup rejected')
    check(len(list(workspace.glob('restored-*')))==1,'no publication on tamper')
    os.mkfifo(src/'unsafe-fifo');check(run(backup_args,'BACKUP OFFLINE TREE\n').returncode==2,'special file rejected');(src/'unsafe-fifo').unlink()
    outside=workspace/'external';outside.write_bytes(b'external');os.link(outside,src/'external-link');check(run(backup_args,'BACKUP OFFLINE TREE\n').returncode==2,'external hardlink rejected')
    check(run(['--backup-offline-os-tree','/'],'BACKUP OFFLINE TREE\n').returncode==2,'live root rejected')
    check(run(['--restore-offline-os-tree',str(workspace),'../source',digest],'RESTORE OFFLINE TREE\n').returncode==2,'archive traversal rejected')
    print(f'{checks} real offline OS tree assertions passed')
finally:
    shutil.rmtree(workspace)
    if created:base.rmdir()
