#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Run trusted distro executables as uid/gid 65534 in a restored synthetic root.

Never execute code from a user's backup. No mounts, networking, host package
changes, booting or real system paths are used as recovery targets.
"""
import hashlib
import os
import pathlib
import re
import shutil
import stat
import subprocess
import sys
import tempfile

if os.getuid() != 0:
    print('SKIP: isolated root context required for chroot fixture')
    sys.exit(77)

CHROOT = pathlib.Path('/usr/sbin/chroot')
LDD = pathlib.Path('/usr/bin/ldd')
PROGRAMS = ('/usr/bin/dpkg-query', '/usr/bin/sha256sum', '/usr/bin/id')
ENV = {'PATH': '/usr/bin:/bin', 'LC_ALL': 'C', 'HOME': '/'}
if not all(pathlib.Path(p).is_file() for p in (CHROOT, LDD, *PROGRAMS)):
    print('SKIP: required distro tools unavailable'); sys.exit(77)
# Only use root-owned non-writable distro binaries/libraries. ldd is never
# run on a restored or caller-provided executable.
def trusted(path):
    real = pathlib.Path(path).resolve(strict=True)
    assert real.is_file() and real.stat().st_uid == 0
    assert not real.stat().st_mode & 0o6022, real
    assert str(real).startswith(('/usr/lib/', '/usr/bin/', '/usr/sbin/', '/lib/', '/lib64/')), real
    return real

for p in (CHROOT, LDD, *PROGRAMS): trusted(p)
base = pathlib.Path('/var/lib/syspulse-offline-recovery')
created = not base.exists()
if created: base.mkdir(mode=0o700)
if base.is_symlink() or base.stat().st_uid != 0 or stat.S_IMODE(base.stat().st_mode) != 0o700:
    print('SKIP: reserved root-only workspace unavailable'); sys.exit(77)
w = pathlib.Path(tempfile.mkdtemp(prefix='userspace-fixture-', dir=base))
s = w/'source'; s.mkdir(mode=0o755)
checks = 0

def check(ok, name):
    global checks
    assert ok, name
    checks += 1
    print('PASS:', name, flush=True)

def native(args, consent=''):
    r = subprocess.run([sys.argv[1], *args], input=consent, text=True, stdout=subprocess.PIPE,
                       stderr=subprocess.STDOUT, env=ENV, timeout=120)
    print(r.stdout, flush=True)
    return r

def guest(root, *args):
    # chroot establishes the synthetic root and drops supplementary groups,
    # uid and gid BEFORE exec. All programs below are known, copied distro files.
    return subprocess.run([str(CHROOT), '--userspec=65534:65534', '--groups=65534', str(root), *args],
                          stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                          text=True, env=ENV, timeout=10, close_fds=True)

try:
    files = set(PROGRAMS)
    for p in PROGRAMS:
        r = subprocess.run([str(LDD), p], check=True, text=True, capture_output=True, env=ENV, timeout=10)
        for line in r.stdout.splitlines():
            if 'not found' in line: raise AssertionError(line)
            m = re.search(r'(?:=>\s+|^\s*)(/[^\s]+)\s+\(', line)
            if m: files.add(m[1])
    # Copy files at their loader-visible names, dereferencing only trusted
    # host library symlinks. No host links or device nodes enter the fixture.
    originals = {}
    for name in sorted(files):
        real = trusted(name)
        dest = s/name.lstrip('/')
        dest.parent.mkdir(parents=True, exist_ok=True, mode=0o755)
        shutil.copy2(real, dest)
        dest.chmod(stat.S_IMODE(real.stat().st_mode) & 0o755)
        originals[name] = hashlib.sha256(real.read_bytes()).hexdigest()
    status = s/'var/lib/dpkg/status'; status.parent.mkdir(parents=True, mode=0o755)
    status.write_text('Package: syspulse-lab-fixture\nStatus: install ok installed\nPriority: optional\nSection: misc\nInstalled-Size: 1\nMaintainer: SysPulse Lab <lab@example.invalid>\nArchitecture: all\nVersion: 1.0\nDescription: disposable recovery fixture\n\n')
    config = s/'etc/lab-config'; config.parent.mkdir(mode=0o755)
    config.write_bytes(b'known healthy configuration\n')
    expected = hashlib.sha256(config.read_bytes()).hexdigest()
    uid = guest(s, '/usr/bin/id', '-u')
    if uid.returncode != 0 and 'Operation not permitted' in uid.stderr:
        print('SKIP: chroot capability unavailable'); sys.exit(77)
    check(uid.returncode == 0 and uid.stdout.strip() == '65534', 'guest uid is unprivileged')
    gid = guest(s, '/usr/bin/id', '-g')
    check(gid.returncode == 0 and gid.stdout.strip() == '65534', 'guest gid is unprivileged')
    groups = guest(s, '/usr/bin/id', '-G')
    check(groups.returncode == 0 and groups.stdout.strip() == '65534', 'supplementary privileged groups absent')
    def package(root): return guest(root, '/usr/bin/dpkg-query', '-W', '-f=${Status} ${Version}\\n', 'syspulse-lab-fixture')
    def checksum(root): return guest(root, '/usr/bin/sha256sum', '/etc/lab-config')
    def healthy(root):
        p, h = package(root), checksum(root)
        return p.returncode == 0 and p.stdout.strip() == 'install ok installed 1.0' and h.returncode == 0 and h.stdout.split()[0] == expected
    check(healthy(s), 'real distro tools and fixture package database work before failure')
    r = native(['--backup-offline-os-tree', str(w)], 'BACKUP OFFLINE TREE\n')
    check(r.returncode == 0, 'native healthy userspace backup')
    digest = re.findall(r'Tree SHA256: ([0-9a-f]{64})', r.stdout)[-1]
    backup = next(w.glob('backup-*'))
    # Damage a real executable and its data. No host executable is changed.
    (s/'usr/bin/dpkg-query').unlink()
    status.write_text('')
    config.unlink()
    check(package(s).returncode != 0 and checksum(s).returncode != 0, 'actual executable and configuration failure reproduced')
    r = native(['--apply-offline-os-rollback', str(w), backup.name, digest], 'APPLY OFFLINE ROLLBACK\n')
    check(r.returncode == 0, 'native transactional rollback applied')
    tx = re.search(r'Transaction: (rollback-[0-9a-f]{32})', r.stdout)[1]
    before = re.search(r'Before SHA256: ([0-9a-f]{64})', r.stdout)[1]
    check(healthy(s), 'restored real userspace executes and reads recovered configuration and package state')
    check(all(hashlib.sha256((s/name.lstrip('/')).read_bytes()).hexdigest() == value for name, value in originals.items()), 'all restored executable/library bytes match original distro files')
    check(not (w/tx/'payload/usr/bin/dpkg-query').exists() and (w/tx/'prechange/var/lib/dpkg/status').read_bytes() == b'', 'damaged tree and independent pre-change copy retained')
    check(healthy(backup/'payload'), 'original archived userspace independently executes')
    r = native(['--inspect-offline-os-rollback', str(w), tx, before, digest])
    check(r.returncode == 0 and 'RESTORED ACTIVE' in r.stdout, 'read-only transaction state verified after real userspace execution')
    r = native(['--undo-offline-os-rollback', str(w), tx, before, digest], 'UNDO OFFLINE ROLLBACK\n')
    check(r.returncode == 0 and not healthy(s), 'undo reverses recovery without losing replacement')
    check(healthy(w/tx/'payload'), 'held replacement still runs after undo')
    check(all(hashlib.sha256(trusted(name).read_bytes()).hexdigest() == value for name, value in originals.items()), 'host executables and libraries unchanged')
    print(f'{checks} actual restored userspace checks passed; not a firmware boot or full OS restore')
finally:
    shutil.rmtree(w)
    if created: base.rmdir()
