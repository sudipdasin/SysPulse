#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Opt-in full logical image capacity and controlled concurrent mutation qualification.
Run as an ordinary user on a disposable local filesystem. No block devices,
network access, privilege changes or third-party package installation.
A sparse 8 GiB file proves streaming correctness, not physical disk speed.
"""
import argparse
import os
import pathlib
import subprocess
import tempfile
import time

p = argparse.ArgumentParser(description=__doc__)
p.add_argument('executable', type=pathlib.Path)
p.add_argument('--component', action='store_true', help='standalone evidence test CLI (without --technology-operation)')
p.add_argument('--races-only', action='store_true')
a = p.parse_args()
if os.getuid() == 0 or os.getuid() != os.geteuid() or os.getgid() != os.getegid():
    raise SystemExit('ordinary account required')
exe = [str(a.executable.resolve(strict=True))] + ([] if a.component else ['--technology-operation'])


def expect(args, rc, needle):
    start = time.monotonic()
    r = subprocess.run([*exe, *map(str, args)], capture_output=True, text=True, timeout=75)
    assert r.returncode == rc and needle in r.stdout, (r.returncode, r.stdout, r.stderr)
    print(f'PASS {needle}: {time.monotonic() - start:.3f}s', flush=True)
    return r.stdout


def sparse(path, length):
    with path.open('xb') as f:
        f.truncate(length)
        f.seek(length - 4)
        f.write(b'LAST')


def race(path, action, label):
    st = path.stat()
    proc = subprocess.Popen([*exe, 'image-fingerprint', str(path)], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    try:
        deadline = time.monotonic() + 3
        observed = False
        while time.monotonic() < deadline and proc.poll() is None:
            try:
                fds = list(pathlib.Path(f'/proc/{proc.pid}/fd').iterdir())
            except OSError:
                break
            for fd in fds:
                try:
                    actual = fd.stat()
                    if (actual.st_dev, actual.st_ino) == (st.st_dev, st.st_ino):
                        info = pathlib.Path(f'/proc/{proc.pid}/fdinfo/{fd.name}').read_text()
                        position = next(int(line.split()[1]) for line in info.splitlines() if line.startswith('pos:'))
                        if position > 0:
                            observed = True
                            break
                except OSError:
                    continue
            if observed:
                break
            time.sleep(.001)
        assert observed and proc.poll() is None, 'fixture did not observe open source descriptor'
        action()
        out, err = proc.communicate(timeout=75)
        assert proc.returncode in (2, 4) and 'SHA256:' not in out, (proc.returncode, out, err)
        print(f'PASS {label}: concurrent substitution refused without digest', flush=True)
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait()


with tempfile.TemporaryDirectory(prefix='sp-large-evidence-') as temp:
    root = pathlib.Path(temp)
    if not a.races_only:
        image = root / 'full-capacity'
        sparse(image, 8 * 1024**3)
        start = time.monotonic()
        digest = subprocess.check_output(['/usr/bin/sha256sum', str(image)], text=True, timeout=75).split()[0]
        print(f'Independent SHA256: {digest}; {time.monotonic() - start:.3f}s', flush=True)
        out = expect(['verify-fingerprint', image, digest], 0, 'SHA256 matches the supplied digest')
        assert 'Bytes: 8589934592\n' in out and f'SHA256: {digest}\n' in out
        image.unlink()
    # Size sufficient to synchronize on the actual source descriptor; no sleeps
    # or timing-only claim of mutation. All changes are confined to this fixture.
    length = 1024**3
    image = root / 'image'
    sparse(image, length)
    def write_in_place():
        with image.open('r+b') as f:
            f.write(b'CHANGED')
            f.flush()
            os.fsync(f.fileno())
    race(image, write_in_place, 'in-place content mutation')
    image.unlink()
    sparse(image, length)
    def replace_file():
        image.rename(root / 'original')
        image.write_bytes(b'replacement')
    race(image, replace_file, 'source inode replacement')
    image.unlink()
    (root / 'original').unlink()
    parent = root / 'parent'
    parent.mkdir()
    sparse(parent / 'image', length)
    def replace_parent():
        parent.rename(root / 'old-parent')
        parent.symlink_to(root / 'old-parent', target_is_directory=True)
    race(parent / 'image', replace_parent, 'ancestor symlink substitution')
print('PASS full requested qualification', flush=True)
