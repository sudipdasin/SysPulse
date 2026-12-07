#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Real-file, ordinary-user reversible CleanerML compaction checks."""
import hashlib, os, pathlib, pwd, re, shutil, subprocess, sys, tempfile

if os.getuid() == 0:
    sys.exit(77)
cli = sys.argv[1]
cache = pathlib.Path(pwd.getpwuid(os.getuid()).pw_dir) / '.cache'
cache.mkdir(mode=0o700, exist_ok=True)
app = pathlib.Path(tempfile.mkdtemp(prefix='syspulse-r151-', dir=cache))
transactions = []
n = 0

def check(value, message):
    global n
    n += 1
    if not value:
        raise AssertionError(message)

def call(op, rule, selector, digest, *args):
    return subprocess.run([cli, '--technology-operation', op, str(rule), selector, digest, *args],
                          text=True, capture_output=True, timeout=45)

def fixture(name, data, mode=0o600):
    src = app / name
    src.write_bytes(data)
    src.chmod(mode)
    selector = '$HOME/.cache/' + app.name + '/' + name
    rule = app / (name + '.xml')
    rule.write_text('<cleaner id="fixture"><option id="cache"><action command="delete" search="file" path="' + selector + '"/></option></cleaner>')
    digest = hashlib.sha256(data).hexdigest()
    q = call('cleanerml-quarantine', rule, selector, digest, 'APPLY')
    check(q.returncode == 0, q.stdout + q.stderr)
    txn = re.search(r'Transaction: ([a-f0-9]{32})', q.stdout).group(1)
    path = cache / '.syspulse-quarantine' / txn
    transactions.append(path)
    check(not src.exists() and (path / 'payload').read_bytes() == data, 'independent quarantine readback')
    return src, rule, selector, digest, txn, path

try:
    data = b'SysPulse compactable test cache\n' * 100000
    src, rule, selector, digest, txn, path = fixture('one.dat', data, 0o644)
    plain, packed = path / 'payload', path / 'payload.z'
    original_blocks = plain.stat().st_blocks
    check(call('cleanerml-compact', rule, selector, digest, txn, 'NO').returncode == 2, 'explicit approval')
    check(call('cleanerml-compact', rule, selector, '0' * 64, txn, 'APPLY').returncode == 2 and plain.exists(), 'receipt mismatch')
    r = call('cleanerml-compact', rule, selector, digest, txn, 'APPLY')
    check(r.returncode == 0, r.stdout + r.stderr)
    check(not plain.exists() and packed.is_file() and packed.stat().st_blocks < original_blocks, 'actual allocation reduction')
    saved = packed.read_bytes()
    check((path/'compact.receipt').read_text() == 'SYSPULSE-COMPACT-1\n'+hashlib.sha256(saved).hexdigest()+'\n','durable compressed representation binding')
    check(call('cleanerml-compact', rule, selector, digest, txn, 'APPLY').returncode == 2, 'compaction replay refused')
    src.write_bytes(b'new live cache')
    check(call('cleanerml-restore', rule, selector, digest, txn, 'APPLY').returncode == 4 and src.read_bytes() == b'new live cache', 'destination collision')
    src.unlink()
    for invalid in [saved[:-1], saved+b'extra', b'SPQ1'+b'\xff'*4+saved[8:], saved[:16]+bytes([saved[16]^0x20])+saved[17:]]:
        packed.write_bytes(invalid)
        check(call('cleanerml-restore', rule, selector, digest, txn, 'APPLY').returncode == 2 and not src.exists(), 'invalid archive rejected')
    packed.write_bytes(saved[:8]+(0o600).to_bytes(4,'little')+saved[12:])
    check(call('cleanerml-restore', rule, selector, digest, txn, 'APPLY').returncode == 2 and not src.exists(), 'valid payload with tampered mode header rejected')
    packed.write_bytes(saved)
    plain.write_bytes(data)
    check(call('cleanerml-restore', rule, selector, digest, txn, 'APPLY').returncode == 4 and plain.exists() and packed.exists(), 'interrupted dual representation preserved')
    plain.unlink()
    check(call('cleanerml-restore', rule, selector, digest, txn, 'APPLY').returncode == 0, 'compressed restore')
    check(src.read_bytes() == data and src.stat().st_mode & 0o777 == 0o644 and not packed.exists(), 'independent content and mode readback')
    check(call('cleanerml-restore', rule, selector, digest, txn, 'APPLY').returncode == 2, 'restore replay refused')
    src, rule, selector, digest, txn, path = fixture('legacy.dat', b'legacy private payload' * 4096, 0o644)
    check(call('cleanerml-compact', rule, selector, digest, txn, 'APPLY').returncode == 0,'legacy compatibility fixture')
    (path/'compact.receipt').unlink()
    check(call('cleanerml-restore', rule, selector, digest, txn, 'APPLY').returncode == 0 and src.stat().st_mode & 0o777 == 0o600,'unbound legacy mode restored privately')
    for name, data, mode in [('random.dat', os.urandom(32768), 0o600), ('small.dat', b'a'*100, 0o600), ('mode.dat', b'a'*65536, 0o640)]:
        src, rule, selector, digest, txn, path = fixture(name, data, mode)
        check(call('cleanerml-compact', rule, selector, digest, txn, 'APPLY').returncode == 3, 'no allocation benefit or unsupported mode refused')
        check((path/'payload').read_bytes() == data and not (path/'payload.z').exists(), 'original preserved')
        check(call('cleanerml-restore', rule, selector, digest, txn, 'APPLY').returncode == 0 and src.read_bytes() == data, 'plain restore retained')
    src, rule, selector, digest, txn, path = fixture('xattr.dat', b'x'*65536)
    try:
        os.setxattr(path/'payload', 'user.syspulse_test', b'preserve')
    except OSError as exc:
        print('Extended attribute fixture unavailable:', exc)
    else:
        check(call('cleanerml-compact', rule, selector, digest, txn, 'APPLY').returncode == 3, 'extended attributes refused')
        check(os.getxattr(path/'payload', 'user.syspulse_test') == b'preserve', 'extended attributes preserved')
    print(f'{n} real-file compaction checks passed; no external tool or user data used')
finally:
    for path in transactions:
        shutil.rmtree(path, ignore_errors=True)
    shutil.rmtree(app)
