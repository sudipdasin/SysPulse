#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Independently validate signed native release snapshots before publication.
No networking, signing, installation, key enrollment or Git mutation.
"""
import argparse
from datetime import datetime, timezone, timedelta
from email.utils import parsedate_to_datetime, format_datetime
import hashlib
import json
import os
from pathlib import Path
import re
import stat
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
KEY = ROOT / 'native-core/packaging/template/usr/share/syspulse-native-preview/update-keys/alpha.gpg'
PIN = '1d16b08d5bf50ba03cd8f294a94ef7f5259f9c5f4795a39134e9fde4b5968dc6'
TRAIN_PIN = 'ff976d982c83449e9a839209ad2ecb78196408737c196d149ba994c2f866cd54'
TRAIN_PINS = {TRAIN_PIN, '35344ab4e8bc1546b6c951feee736a753a68bda4c0ee87234b568246c736e9d9'}
STAGES = ('bootstrap', 'first', 'second')
VERSION = re.compile(r'3\.0\.0~native\.r[1-9][0-9]{0,5}\+preview[1-9][0-9]{0,5}', re.ASCII)
LIMIT = 64 * 1024 * 1024
META = ('InRelease', 'Release', 'Release.gpg', 'Packages')


def require(ok, msg):
    if not ok:
        raise ValueError(msg)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def directory(path, *, parent=None):
    fd = os.open(path, os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW | os.O_CLOEXEC, dir_fd=parent)
    s = os.fstat(fd)
    if s.st_mode & 0o022:
        os.close(fd)
        raise ValueError('writable snapshot directory')
    return fd


def read_at(parent, name, limit):
    fd = os.open(name, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK | os.O_CLOEXEC, dir_fd=parent)
    with os.fdopen(fd, 'rb') as f:
        before = os.fstat(f.fileno())
        require(stat.S_ISREG(before.st_mode) and before.st_nlink == 1 and not before.st_mode & 0o022 and 0 < before.st_size <= limit, 'unsafe or oversized snapshot file')
        data = f.read(limit + 1)
        after = os.fstat(f.fileno())
        require(len(data) == before.st_size and len(data) <= limit and (before.st_dev, before.st_ino, before.st_size, before.st_mtime_ns, before.st_ctime_ns) == (after.st_dev, after.st_ino, after.st_size, after.st_mtime_ns, after.st_ctime_ns), 'snapshot file changed during read')
    return data


def expected_entries(stage, train):
    require(stage in STAGES and len(train) == 4, 'invalid release train')
    start = {'3.0.0~native.r110+preview1':110, '3.0.0~native.r113+preview1':113}.get(train[0]['version'])
    require(start is not None, 'unreviewed train baseline')
    entries = train[:2 + STAGES.index(stage)]
    for i, e in enumerate(train):
        require(e['version'] == f'3.0.0~native.r{start+i}+preview1' and VERSION.fullmatch(e['version']) and re.fullmatch(r'[0-9a-f]{64}', e['sha256']) and type(e['bytes']) is int and 0 < e['bytes'] <= LIMIT, 'invalid reviewed release identity')
    return entries


def verify(stage, snapshot, train, *, now=None, allow_expired=False, key=KEY, pin=PIN):
    # Test-only key and time overrides are not exposed through the production CLI.
    now = now or datetime.now(timezone.utc)
    entries = expected_entries(stage, train)
    key = Path(key)
    kfd = directory(key.parent)
    try:
        anchor = read_at(kfd, key.name, 65536)
    finally:
        os.close(kfd)
    require(sha(anchor) == pin, 'pinned production trust anchor mismatch')
    root = directory(snapshot)
    files = {}
    try:
        require(set(os.listdir(root)) == set(META) | {'pool'}, 'unexpected snapshot root inventory')
        for name in META:
            files[name] = read_at(root, name, 65536)
        pool = directory('pool', parent=root)
        try:
            names = {e['version'] + '.deb' for e in entries}
            require(set(os.listdir(pool)) == names, 'unexpected package pool inventory')
            for e in entries:
                name = e['version'] + '.deb'
                data = read_at(pool, name, LIMIT)
                require(len(data) == e['bytes'] and sha(data) == e['sha256'], 'package does not match reviewed bytes')
                files['pool/' + name] = data
        finally:
            os.close(pool)
    finally:
        os.close(root)
    # Exact canonical index bytes, including ordering and no extra metadata.
    index = '\n'.join(f"Package: syspulse-native-preview\nVersion: {e['version']}\nArchitecture: amd64\nFilename: pool/{e['version']}.deb\nSize: {e['bytes']}\nSHA256: {e['sha256']}\n" for e in entries).encode('ascii')
    require(files['Packages'] == index, 'noncanonical signed package index')
    with tempfile.TemporaryDirectory(prefix='syspulse-verify-release-') as tmp:
        home = Path(tmp)
        (home/'anchor.gpg').write_bytes(anchor)
        for name in META:
            (home/name).write_bytes(files[name])
        cmd = ['/usr/bin/gpgv', '--homedir', tmp, '--keyring', str(home/'anchor.gpg')]
        for args in (['--output', str(home/'clear'), str(home/'InRelease')], [str(home/'Release.gpg'), str(home/'Release')]):
            result = subprocess.run(cmd+args, capture_output=True, timeout=20, env={'PATH':'/usr/bin:/bin','LC_ALL':'C'})
            require(result.returncode == 0, 'signature verification failed')
        require((home/'clear').read_bytes() == files['Release'], 'detached and clear-signed metadata disagree')
    lines = files['Release'].decode('ascii').splitlines()
    require(len(lines) == 8 and lines[:4] == ['Origin: SysPulse Community','Label: SysPulse','Suite: native','Architectures: amd64'] and lines[4].startswith('Date: ') and lines[5].startswith('Valid-Until: ') and lines[6:] == ['SHA256:', f' {sha(index)} {len(index)} Packages'], 'invalid canonical Release metadata')
    issued = parsedate_to_datetime(lines[4][6:]); expiry = parsedate_to_datetime(lines[5][13:])
    require(issued.tzinfo is not None and expiry.tzinfo is not None and format_datetime(issued, usegmt=True) == lines[4][6:] and format_datetime(expiry, usegmt=True) == lines[5][13:], 'noncanonical release dates')
    require(expiry - issued == timedelta(days=7) and issued <= now + timedelta(minutes=5), 'invalid release freshness interval')
    require(allow_expired or now < expiry, 'snapshot expired')
    return {'stage':stage,'issued':issued.isoformat(),'expires':expiry.isoformat(),'latest':entries[-1]['version'],'trust_anchor_sha256':pin,'files':{name:sha(data) for name,data in sorted(files.items())},'published':False,'physical_acceptance':False}


def transition(stage, snapshot, previous, train, **kw):
    require((stage == 'bootstrap') == (previous is None), 'exact predecessor required for successive publication')
    cur = verify(stage, snapshot, train, **kw)
    if previous is not None:
        prior = verify(STAGES[STAGES.index(stage)-1], previous, train, allow_expired=True, **kw)
        require(cur['issued'] >= prior['issued'], 'release date moved backwards')
        old = {p:h for p,h in prior['files'].items() if p.startswith('pool/')}
        new = {p:h for p,h in cur['files'].items() if p.startswith('pool/')}
        require(len(new) == len(old)+1 and all(new.get(p) == h for p,h in old.items()), 'predecessor archive changed')
        cur['predecessor'] = {'stage':prior['stage'],'inrelease_sha256':prior['files']['InRelease']}
    return cur


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('stage', choices=STAGES); p.add_argument('snapshot',type=Path); p.add_argument('--previous',type=Path)
    p.add_argument('--manifest',type=Path,default=ROOT/'release-train.json',help='Exact pinned R113 train manifest')
    p.add_argument('--predecessor-only',action='store_true',help='Historical verification only; never a publication receipt')
    a = p.parse_args()
    try:
        manifest = a.manifest.read_bytes()
        require(sha(manifest) in TRAIN_PINS, 'reviewed release train manifest mismatch')
        train = json.loads(manifest)['packages']
        if a.predecessor_only:
            require(a.previous is None, 'historical check does not take a predecessor')
            result = verify(a.stage,a.snapshot,train,allow_expired=True)
            result['purpose'] = 'historical predecessor only; NOT eligible for publication'
        else:
            result = transition(a.stage,a.snapshot,a.previous,train)
            result['purpose'] = 'offline signature and transition verification; NOT authorization to publish'
        print(json.dumps(result,indent=2,sort_keys=True))
    except (ValueError, OSError, subprocess.SubprocessError, KeyError, TypeError) as e:
        p.exit(1, 'Snapshot rejected: '+str(e)+'\n')

if __name__ == '__main__':
    main()
