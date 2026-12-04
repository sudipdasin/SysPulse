# SPDX-License-Identifier: GPL-3.0-or-later
"""Exercise actual kernel/initramfs recovery staging, not firmware boot."""
import hashlib
import os
from pathlib import Path
import shutil
import stat
import subprocess
import sys
import tempfile


def skip(reason):
    print('SKIP:', reason)
    raise SystemExit(77)


def trusted(p):
    try:
        s = Path(p).lstat()
        return stat.S_ISREG(s.st_mode) and s.st_uid == 0 and not s.st_mode & 0o022 and bool(s.st_mode & 0o111)
    except OSError:
        return False


def sha(p):
    h = hashlib.sha256()
    with p.open('rb') as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b''):
            h.update(chunk)
    return h.hexdigest()


if os.getuid() == 0 or os.getuid() != os.geteuid():
    skip('ordinary user required')
if not all(trusted(x) for x in ['/usr/bin/lsinitramfs', '/usr/bin/unmkinitramfs']):
    skip('trusted initramfs inspectors unavailable')
require_efi = '--require-efi' in sys.argv[2:]
if require_efi and (not all(trusted(x) for x in ['/usr/bin/grub-script-check', '/usr/bin/grub-mkstandalone', '/usr/bin/grub-file']) or not Path('/usr/lib/grub/x86_64-efi').is_dir()):
    skip('trusted GRUB EFI tools or platform modules unavailable')
for kernel in sorted(Path('/boot').glob('vmlinuz-*'), reverse=True):
    release = kernel.name.removeprefix('vmlinuz-')
    initrd = kernel.with_name('initrd.img-' + release)
    if all(x.is_file() and not x.is_symlink() and os.access(x, os.R_OK) and 0 < x.stat().st_size <= 256 * 1024**2 for x in (kernel, initrd)):
        break
else:
    skip('readable installed kernel/initramfs pair unavailable')
with tempfile.TemporaryDirectory(prefix='sp67-grub-') as temp:
    workspace = Path(temp) / 'SysPulse-boot-recovery-qualification'
    workspace.mkdir(mode=0o700)
    initial = {p: sha(p) for p in (kernel, initrd)}
    for p in initial:
        shutil.copyfile(p, workspace / p.name)
    uuid = '11111111-2222-3333-4444-555555555555'  # intentionally non-target fixture
    args = [sys.argv[1], '--build-grub-rescue', release, str(workspace), uuid, uuid, 'root-boot', initial[kernel], initial[initrd]]
    r = subprocess.run(args, input='BUILD GRUB RESCUE\n', text=True, capture_output=True, timeout=240)
    print(r.stdout, r.stderr)
    assert r.returncode in (0, 3), r.returncode
    dest = workspace / ('SysPulse-rescue-' + release)
    status = (dest / 'QUALIFICATION.txt').read_text()
    assert 'BOOT_TEST=NOT_RUN\n' in status and 'INSTALLATION=NOT_PERFORMED\n' in status
    has_efi = 'EFI_IMAGE=STRUCTURE_VERIFIED_UNSIGNED\n' in status
    assert r.returncode == (0 if has_efi else 3)
    assert not require_efi or has_efi
    expected = {kernel.name, initrd.name, 'grub.cfg.candidate', 'QUALIFICATION.txt'}
    if has_efi:
        expected.add('BOOTX64.EFI.candidate')
    seen = set()
    for line in (dest / 'SHA256SUMS').read_text().splitlines():
        digest, name = line.split('  ', 1)
        assert name in expected and name not in seen
        seen.add(name)
        assert sha(dest / name) == digest
    assert seen == expected and {p.name for p in dest.iterdir()} == expected | {'SHA256SUMS'}
    for p, digest in initial.items():
        assert sha(p) == sha(workspace / p.name) == sha(dest / p.name) == digest
    print('PASS:', len(seen), 'manifest entries; original kernel/initramfs unchanged; EFI generation:', has_efi, '; boot not tested')
