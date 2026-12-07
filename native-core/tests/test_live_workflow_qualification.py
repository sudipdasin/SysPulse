#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Exercise exact public native operations with disposable real upstream data."""
import hashlib, os, pathlib, re, subprocess, sys, tempfile
cli, tool = sys.argv[1:]
if os.getuid() == 0:
    sys.exit(77)
required = {
    'restic': ['/usr/bin/restic'],
    'ddrescue': ['/usr/bin/ddrescue'],
    'partclone': ['/usr/sbin/mke2fs', '/usr/sbin/partclone.ext4', '/usr/sbin/partclone.chkimg', '/usr/sbin/debugfs', '/usr/sbin/e2fsck'],
    'lynis': ['/usr/sbin/lynis'],
    'udisks': ['/usr/bin/busctl', '/usr/bin/udisksctl'],
}
missing = [p for p in required[tool] if not pathlib.Path(p).is_file()]
if missing:
    print('SKIP missing distribution prerequisites:', ', '.join(missing))
    sys.exit(77)

def call(*args):
    return subprocess.run([cli, '--technology-operation', *map(str,args)], capture_output=True, text=True, timeout=450)

def ok(*args):
    r = call(*args)
    if r.returncode != 0:
        raise RuntimeError(f'Exact operation failed: {args[0]} {r.returncode}: {r.stdout[:300]}')
    return r.stdout

with tempfile.TemporaryDirectory(prefix='syspulse-live-qualification-') as work:
    w = pathlib.Path(work)
    data = b'SysPulse independent runtime qualification\n' * 1024
    sha = hashlib.sha256(data).hexdigest()
    if tool == 'restic':
        password = w/'password';password.write_text(os.urandom(32).hex()+'\n');password.chmod(0o600)
        source = w/'source';source.mkdir(mode=0o700)
        payload = source/'payload';payload.write_bytes(data);payload.chmod(0o600)
        ok('restic-local',w,'init','APPLY');ok('restic-local',w,'backup','APPLY')
        first = re.findall(r'^[a-f0-9]{64}$',ok('restic-local',w,'snapshots'),re.M)
        assert len(first)==1
        second_data = b'changed content\n' + data
        payload.write_bytes(second_data);ok('restic-local',w,'backup','APPLY')
        all_ids = re.findall(r'^[a-f0-9]{64}$',ok('restic-local',w,'snapshots'),re.M)
        assert len(all_ids)==2 and len(set(all_ids))==2 and first[0] in all_ids
        second = next(i for i in all_ids if i != first[0]);ok('restic-local',w,'check')
        for ident, expected in [(first[0],data),(second,second_data)]:
            ok('restic-local',w,'restore',ident,'APPLY')
            restored = w/('restore-'+ident)/str(payload).lstrip('/')
            assert restored.read_bytes()==expected
            assert call('restic-local',w,'restore',ident,'APPLY').returncode==2
    elif tool == 'ddrescue':
        image=w/'input.img';image.write_bytes(data);image.chmod(0o600)
        ok('recovery-local',w,'ddrescue-copy',sha,'APPLY')
        assert (w/'output.img').read_bytes()==data
        assert call('recovery-local',w,'ddrescue-copy',sha,'APPLY').returncode==2
    elif tool == 'partclone':
        source=w/'fixture';source.mkdir(mode=0o700);(source/'payload').write_bytes(data)
        image=w/'input.img';image.touch(mode=0o600)
        with image.open('r+b') as f:f.truncate(16*1024*1024)
        subprocess.run(['/usr/sbin/mke2fs','-q','-t','ext4','-F','-d',str(source),str(image)],check=True,timeout=40,capture_output=True)
        sha=hashlib.sha256(image.read_bytes()).hexdigest()
        ok('recovery-local',w,'partclone-clone',sha,'APPLY')
        image.unlink();(w/'output.img').rename(image);image.chmod(0o600);(w/'partclone.log').unlink(missing_ok=True)
        sha=hashlib.sha256(image.read_bytes()).hexdigest()
        ok('recovery-local',w,'partclone-check',sha,'APPLY');(w/'partclone.log').unlink(missing_ok=True)
        ok('recovery-local',w,'partclone-restore',sha,'APPLY')
        check=subprocess.run(['/usr/sbin/debugfs','-R','cat /payload',str(w/'output.img')],capture_output=True,check=True,timeout=40)
        assert check.stdout==data
    elif tool == 'lynis':
        # The explicit test choice is consent to the restricted ordinary-user audit.
        out=ok('lynis-audit','REVIEW');assert 'Warnings:' in out and 'Suggestions:' in out
    else:
        svc=subprocess.run(['/usr/bin/busctl','--system','--no-pager','status','org.freedesktop.UDisks2'],capture_output=True,timeout=5)
        if svc.returncode:
            print('SKIP: UDisks2 service unavailable');sys.exit(77)
        assert 'Block objects:' in ok('udisks-inventory')
print('PASS: real exact application workflow, independent fixture evidence:',tool)
