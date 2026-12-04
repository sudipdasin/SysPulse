#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Real CLI apply/interrupt/recovery, private disposable ordinary-user files only."""
import hashlib
import os
from pathlib import Path
import signal
import subprocess
import sys
import tempfile
import time

if os.getuid() == 0:
    sys.exit(77)
exe = sys.argv[1]

def sha(p):
    h = hashlib.sha256()
    with p.open('rb') as f:
        for block in iter(lambda: f.read(1 << 20), b''):
            h.update(block)
    return h.hexdigest()

def run(args, consent=''):
    return subprocess.run([exe, *args], input=consent, text=True,
                          capture_output=True, timeout=120)

with tempfile.TemporaryDirectory(prefix='SysPulse-image-recovery-') as name:
    work = Path(name)
    os.umask(0o077)
    source, target, pre = (work / x for x in ('source.img', 'target.img', 'preimage.img'))
    for p, c in ((source, b'n'), (target, b'o')):
        with p.open('wb') as f:
            for _ in range(64):
                f.write(c * (1 << 20))
    old, new = sha(target), sha(source)
    args = ['--apply-private-image-transaction', name, source.name, target.name, pre.name, new]
    assert run(args, 'NO\n').returncode != 0 and not pre.exists() and sha(target) == old
    with subprocess.Popen([exe, *args], stdin=subprocess.PIPE, stdout=subprocess.DEVNULL,
                          stderr=subprocess.PIPE) as child:
        child.stdin.write(b'RESTORE PRIVATE IMAGE\n'); child.stdin.flush()
        deadline = time.monotonic() + 60
        while time.monotonic() < deadline and child.poll() is None:
            try:
                hold = os.getxattr(target, 'user.syspulse.image_restore_hold')
            except OSError:
                time.sleep(.002)
                continue
            if hold:
                child.kill()
                break
        try:
            rc = child.wait(timeout=5)
        except subprocess.TimeoutExpired:
            child.kill(); child.wait(); raise
        assert rc == -signal.SIGKILL, 'did not observe a live held transaction'
    assert pre.exists() and sha(pre) == old and sha(source) == new
    assert os.getxattr(target, 'user.syspulse.image_restore_hold')
    observed = sha(target)
    bypass = args.copy(); bypass[-2] = 'different.img'
    assert run(bypass, 'RESTORE PRIVATE IMAGE\n').returncode != 0 and not (work/'different.img').exists()
    recovery = ['--recover-private-image-transaction', name, target.name, pre.name, new, old, observed]
    assert run(recovery, 'NO\n').returncode != 0 and sha(target) == observed
    r = run(recovery, 'RECOVER PRIVATE IMAGE\n')
    print(r.stdout, r.stderr)
    assert r.returncode == 0, r
    assert sha(target) == old and sha(pre) == old and sha(source) == new
    assert sha(work/'preimage.img.interrupted-image') == observed
    assert (work/'preimage.img.rollback-complete').is_file()
    assert 'user.syspulse.image_restore_hold' not in os.listxattr(target)
    assert run(recovery, 'RECOVER PRIVATE IMAGE\n').returncode != 0
    final = run(bypass, 'RESTORE PRIVATE IMAGE\n')
    assert final.returncode == 0 and sha(target) == new and sha(work/'different.img') == old
    print('PASS: actual public CLI killed with durable hold, alternate name refused, verified recovery, replay refusal and new reviewed restoration (64 MiB).')
