#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Test the exact built native fixture route; missing upstream tools are real skips."""
import os
import subprocess
import sys
from pathlib import Path

if not __debug__:
    raise RuntimeError("Fixture assertions must remain enabled")

cli, tool = sys.argv[1:]
prerequisites = {
    'rsync': ['/usr/bin/rsync'],
    'rclone': ['/usr/bin/rclone'],
    'e2fsprogs': ['/usr/sbin/mke2fs', '/usr/sbin/debugfs', '/usr/sbin/e2fsck'],
    'restic': ['/usr/bin/restic'],
    'ddrescue': ['/usr/bin/ddrescue'],
    'partclone': ['/usr/sbin/mke2fs', '/usr/sbin/partclone.ext4', '/usr/sbin/partclone.chkimg', '/usr/sbin/debugfs', '/usr/sbin/e2fsck'],
}
if os.getuid() == 0:
    print('SKIP: ordinary account required')
    sys.exit(77)
if tool == 'admission':
    for args in (['--technology-qualify', 'unknown'], ['--technology-qualify', 'restic', '/tmp/user-repo'], ['--technology-qualify', 'restic; echo x']):
        r = subprocess.run([cli, *args], text=True, capture_output=True, timeout=5)
        assert r.returncode == 2, (args, r.returncode, r.stdout, r.stderr)
    print('3 admission/refusal checks passed; no upstream execution')
    sys.exit(0)
missing = [p for p in prerequisites[tool] if not Path(p).exists()]
if missing:
    print('SKIP: missing ' + ', '.join(missing))
    sys.exit(77)
r = subprocess.run([cli, '--technology-qualify', tool], text=True, capture_output=True, timeout=230)
print(r.stdout, end='')
if r.returncode != 0 or not r.stdout.startswith(f'PASS: {tool} disposable local fixture'):
    print('FAIL: installed tool qualification failed', r.returncode, r.stderr)
    sys.exit(1)
