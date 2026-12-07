#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Explicit disposable-account-only test; never use an actual desktop account."""
import os
import pwd
import subprocess
import sys
import time
from pathlib import Path

if not __debug__:
    raise RuntimeError("Fixture assertions must remain enabled")

cli = sys.argv[1]
home = Path(pwd.getpwuid(os.getuid()).pw_dir)
if os.getuid() == 0 or os.environ.get('SYSPULSE_DISPOSABLE_TEST_HOME') != str(home) or not home.is_dir():
    print('SKIP: explicit disposable account home required')
    sys.exit(77)
path = home / '.syspulse-tech-rsync'
other = home / '.syspulse-tech-receipt-fixture-target'
if path.exists() or path.is_symlink() or other.exists() or other.is_symlink():
    raise RuntimeError('Existing state: refuse to replace')
n = 0
def check(condition, message):
    global n
    assert condition, message
    n += 1

def run(*args):
    return subprocess.run([cli, *args], capture_output=True, text=True, timeout=50)

def status():
    r = run('--technology-status', 'rsync')
    assert r.returncode == 0, r
    return r.stdout

def write(data, mode=0o600):
    path.write_bytes(data)
    path.chmod(mode)

try:
    check('No valid private receipt' in status(), 'missing state')
    r = run('--technology-qualify', 'rsync')
    check(r.returncode == 0 and 'receipt recorded' in r.stdout, 'real fixture persisted')
    original = path.read_bytes()
    check(len(original) == 45 and original[:5] == b'SPT1P', 'exact receipt format')
    check(path.stat().st_mode & 0o7777 == 0o600, 'private file mode')
    check('Historical fixture PASS' in status(), 'actual matching identity')
    bad = bytearray(original); bad[-1] ^= 1
    write(bad); check('identity changed' in status(), 'changed hash cannot pass')
    stale = original[:5] + (int(time.time()) - 8*86400).to_bytes(8, 'big') + original[13:]
    write(stale); check('older than seven days' in status(), 'expiry')
    future = original[:5] + (int(time.time()) + 3600).to_bytes(8, 'big') + original[13:]
    write(future); check('Invalid receipt time' in status(), 'future timestamp')
    write(original[:4] + b'F' + original[5:]); check('did not pass' in status(), 'failed outcome')
    write(original, 0o644); check('No valid private receipt' in status(), 'insecure permissions')
    write(b'malformed'); check('No valid private receipt' in status(), 'malformed receipt')
    r = run('--technology-qualify', 'rsync'); check(r.returncode == 0 and 'receipt unavailable' in r.stdout and path.read_bytes() == b'malformed', 'no overwrite of invalid state')
    path.unlink(); other.write_bytes(original); other.chmod(0o600); path.symlink_to(other)
    check('No valid private receipt' in status(), 'symlink refused')
    r = run('--technology-qualify', 'rsync'); check(r.returncode == 0 and 'receipt unavailable' in r.stdout and path.is_symlink() and other.read_bytes() == original, 'symlink target not overwritten')
    check(run('--technology-status', '../rsync').returncode == 2, 'unknown route refused')
finally:
    path.unlink(missing_ok=True)
    other.unlink(missing_ok=True)
print(f'{n} real disposable-account receipt assertions passed')
