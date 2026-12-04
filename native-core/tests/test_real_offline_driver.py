# SPDX-License-Identifier: GPL-3.0-or-later
"""Qualify recovery of corrupted kernel dependency indexes on a disposable tree.
No module loading, no privileged operation, no live driver tree writes.
"""
import hashlib
import os
from pathlib import Path
import re
import shutil
import stat
import subprocess
import sys
import tempfile


def skip(reason):
    print('SKIP:', reason, flush=True)
    raise SystemExit(77)


def sha(p):
    with p.open('rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest()


def manifest(p, index_only=False):
    result = {}
    for line in p.read_text().splitlines():
        digest, name = line.split('  ', 1)
        assert re.fullmatch('[a-f0-9]{64}', digest)
        assert name not in result and all(x not in ('', '.', '..') for x in name.split('/'))
        assert re.fullmatch(r'[A-Za-z0-9_.+/-]+', name)
        if index_only:
            assert re.fullmatch(r'modules\.[A-Za-z0-9_.]+', name)
        else:
            assert name.startswith('kernel/') or name in ('modules.order', 'modules.builtin', 'modules.builtin.modinfo')
        result[name] = digest
    assert result
    return result


def main():
    if not __debug__:
        raise RuntimeError('qualification requires enabled Python assertions')
    if os.getuid() == 0 or os.getuid() != os.geteuid() or os.getgid() != os.getegid():
        skip('ordinary account required')
    kmod = Path('/usr/bin/kmod')
    if not kmod.is_file() or kmod.is_symlink() or kmod.stat().st_uid != 0 or kmod.stat().st_mode & 0o022:
        skip('trusted kmod unavailable')
    probes = ['usbhid', 'i915', 'snd_hda_intel', 'iwlwifi', 'r8169']
    for source in sorted(Path('/lib/modules').iterdir(), reverse=True):
        release = source.name
        if not re.fullmatch(r'[A-Za-z0-9][A-Za-z0-9.+_-]{0,127}', release) or not (source / 'kernel').is_dir():
            continue
        names = {p.name.split('.ko')[0].replace('-', '_') for p in (source / 'kernel').rglob('*.ko*') if p.is_file()}
        if all(m in names for m in probes) and all((source / x).is_file() for x in ('modules.order', 'modules.builtin', 'modules.builtin.modinfo', 'modules.dep.bin')):
            break
    else:
        skip('stock installed module tree with five target drivers unavailable')
    with tempfile.TemporaryDirectory(prefix='sp68-driver-') as d:
        temp = Path(d)
        if shutil.disk_usage(temp).free < 2 * 1024**3:
            skip('2 GiB disposable workspace unavailable')
        env = {'PATH': '/usr/sbin:/usr/bin:/sbin:/bin', 'LC_ALL': 'C', 'HOME': d, 'TMPDIR': d}
        workspace = temp / 'SysPulse-boot-recovery-driver'; workspace.mkdir(mode=0o700)
        # Hash all regular files before the native rebuild and before offline corruption.
        original = {str(p.relative_to(source)): sha(p) for p in source.rglob('*') if p.is_file() and not p.is_symlink()}
        p = subprocess.run([sys.argv[1], '--rebuild-driver-indexes', release, str(workspace)],
                           input='REBUILD DRIVER INDEXES\n', text=True, capture_output=True, env=env, timeout=240)
        print(p.stdout, p.stderr, flush=True)
        assert p.returncode == 0
        candidate = workspace / ('driver-indexes-' + release)
        indexes = manifest(candidate / 'SHA256SUMS', True)
        modules = manifest(candidate / 'SOURCE-SHA256SUMS')
        assert all(original.get(n) == h for n, h in modules.items())
        assert all(sha(candidate / n) == h for n, h in indexes.items())
        assert 'modules.dep.bin' in indexes
        assert set(p.name for p in candidate.iterdir()) == set(indexes) | {'SHA256SUMS', 'SOURCE-SHA256SUMS'}
        root = temp / 'offline'; tree = root / 'lib/modules' / release; tree.mkdir(parents=True)
        for n, h in modules.items():
            target = tree / n; target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source / n, target)
            assert sha(target) == h
        for n in indexes:
            if (source / n).is_file() and not (source / n).is_symlink():
                shutil.copyfile(source / n, tree / n)
        conf = temp / 'empty-conf'; conf.mkdir()

        def resolve(name):
            return subprocess.run(['modprobe', '--show-depends', '--ignore-install', '-C', str(conf),
                                   '-d', str(root), '-S', release, name], executable=str(kmod),
                                  text=True, capture_output=True, env=env, timeout=15)

        def verify(name):
            p = resolve(name)
            assert p.returncode == 0 and not p.stderr, (name, p.stdout, p.stderr)
            entries = [line.split(' ', 1)[1].split(' ', 1)[0] for line in p.stdout.splitlines() if line.startswith('insmod ')]
            assert entries and any(Path(n).name.split('.ko')[0].replace('-', '_') == name for n in entries), (name, p.stdout)
            for entry in entries:
                path = Path(entry)
                assert path.is_absolute() and path.is_relative_to(tree) and path.is_file(), entry
            return p.stdout

        baseline = {name: verify(name) for name in probes}
        # Damage the offline copy only. Remove all generated index files, never modules.
        for n in indexes:
            (tree / n).unlink(missing_ok=True)
        faults = [name for name in probes if resolve(name).returncode != 0]
        assert len(faults) == len(probes), faults
        print('Confirmed offline dependency resolution failure:', ', '.join(faults), flush=True)
        # Apply exact regenerated indexes to the isolated test tree. Not a live installation.
        for n, h in indexes.items():
            target = tree / n
            assert not target.exists()
            shutil.copyfile(candidate / n, target)
            assert sha(target) == h
        for name in probes:
            repaired = verify(name)
            assert repaired == baseline[name], (name, repaired, baseline[name])
            print('Restored dependency resolution:', name, flush=True)
        assert all(sha(tree / n) == h for n, h in modules.items())
        assert original == {str(p.relative_to(source)): sha(p) for p in source.rglob('*') if p.is_file() and not p.is_symlink()}
        print(f'PASS: {len(probes)} actual offline driver resolution failures repaired; {len(modules)} module source files and {len(original)} installed files unchanged; no module loaded', flush=True)


if __name__ == '__main__':
    main()
