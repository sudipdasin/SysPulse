# SPDX-License-Identifier: GPL-3.0-or-later
"""Real isolated UEFI boot acceptance, not a host bootloader installation.

Requires stock GRUB, QEMU/OVMF, mtools, e2fsprogs, a static C toolchain and
an installed readable kernel/initramfs. No root, mount, host disk or network.
A generated PID1 fixture emits a unique marker on the guest serial port only
if the exact expected kernel and root UUID are observed. Never count skips.
"""
import hashlib
import json
import os
from pathlib import Path
import re
import secrets
import shutil
import stat
import subprocess
import sys
import tempfile
import uuid


def skip(reason):
    print('SKIP:', reason, flush=True)
    raise SystemExit(77)


def trusted(path, executable=True):
    try:
        p = Path(path).resolve(strict=True)
        if not p.is_absolute():
            return False
        for a in [p, *p.parents]:
            s = a.stat()
            if s.st_uid != 0 or s.st_mode & 0o022:
                return False
        s = p.stat()
        return stat.S_ISREG(s.st_mode) and (not executable or bool(s.st_mode & 0o111))
    except OSError:
        return False


TOOLS = ['/usr/bin/cc', '/usr/bin/readelf', '/usr/bin/qemu-system-x86_64',
         '/usr/sbin/mke2fs', '/usr/bin/mformat', '/usr/bin/mmd', '/usr/bin/mcopy',
         '/usr/bin/grub-script-check', '/usr/bin/grub-mkstandalone', '/usr/bin/grub-file',
         '/usr/bin/lsinitramfs', '/usr/bin/unmkinitramfs', '/usr/sbin/sfdisk']
ENV = {'PATH': '/usr/sbin:/usr/bin:/sbin:/bin', 'LC_ALL': 'C'}


def run(args, timeout=30, input=None):
    p = subprocess.run([str(x) for x in args], input=input, text=True,
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                       env=ENV, timeout=timeout, check=False)
    if p.returncode:
        raise RuntimeError(f'{args[0]} exit {p.returncode}: {p.stdout[-8000:]}')
    return p.stdout


def sha(path):
    with Path(path).open('rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest()


def build_init(temp, root, release, root_uuid, token):
    # The fixture is intentionally a tiny static test binary, not product code.
    # It cannot operate on the host: it immediately refuses unless PID == 1.
    source = temp / 'guest-init.c'
    source.write_text(r'''#define _GNU_SOURCE
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/utsname.h>
#include <unistd.h>
#include <fcntl.h>
#include <string.h>
#include <errno.h>
#include <stdio.h>
static const char expected_release[] = ''' + json.dumps(release) + r''';
static const char expected_root[] = ''' + json.dumps('root=UUID=' + root_uuid) + r''';
static const char marker[] = ''' + json.dumps('SYSPULSE_UEFI_BOOT_OK ' + token + '\n') + r''';
int main(void) {
    if (getpid() != 1 || geteuid() != 0) return 125;
    struct utsname u;
    if (uname(&u) || strcmp(u.release, expected_release)) return 126;
    if (mount("proc", "/proc", "proc", 0, "") && errno != EBUSY) return 126;
    if (mount("devtmpfs", "/dev", "devtmpfs", 0, "") && errno != EBUSY) return 126;
    char cmdline[4096] = {0};
    int f = open("/proc/cmdline", O_RDONLY | O_CLOEXEC);
    if (f < 0) return 126;
    ssize_t n = read(f, cmdline, sizeof(cmdline)-1); close(f);
    if (n <= 0 || n >= (ssize_t)sizeof(cmdline)-1) return 126;
    int matched = 0; char *save = 0;
    for (char *p = strtok_r(cmdline, " \n", &save); p; p = strtok_r(0, " \n", &save)) {
        if (!strncmp(p, "root=", 5)) { if (strcmp(p, expected_root) || matched) return 126; matched = 1; }
    }
    if (!matched) return 126;
    f = open("/dev/ttyS0", O_WRONLY | O_NOCTTY | O_CLOEXEC);
    if (f < 0) return 126;
    if (write(f, marker, sizeof(marker)-1) != (ssize_t)(sizeof(marker)-1)) return 126;
    if (close(f)) return 126;
    sync();
    if (reboot(RB_POWER_OFF)) return 126;
    return 126;
}
''')
    for d in ('sbin', 'dev', 'proc', 'sys', 'run', 'tmp', 'boot', 'etc'):
        (root / d).mkdir(parents=True, exist_ok=True)
    init = root / 'sbin/init'
    run(['/usr/bin/cc', '-static', '-O2', '-Wall', '-Wextra', '-Werror', str(source), '-o', str(init)])
    elf = run(['/usr/bin/readelf', '-h', '-l', str(init)])
    assert 'Advanced Micro Devices X86-64' in elf and 'INTERP' not in elf
    # Refusal test: a normal host process is never permitted to mount or reboot.
    p = subprocess.run([str(init)], env=ENV, timeout=5, check=False)
    assert p.returncode == 125
    return init


def main():
    if not __debug__:
        raise RuntimeError('qualification requires enabled Python assertions')
    if os.getuid() == 0 or os.getuid() != os.geteuid() or os.getgid() != os.getegid():
        skip('ordinary account required')
    if len(sys.argv) not in (2, 3) or (len(sys.argv) == 3 and sys.argv[2] != '--fixture-only'):
        raise SystemExit(2)
    fixture_only = len(sys.argv) == 3
    needed = TOOLS[:2] if fixture_only else TOOLS
    missing = [p for p in needed if not trusted(p)]
    if missing:
        skip('trusted prerequisites unavailable: ' + ', '.join(missing))
    if not fixture_only and not Path('/usr/lib/grub/x86_64-efi').is_dir():
        skip('GRUB EFI platform unavailable')
    firmware = None
    if not fixture_only:
        for code, vars_ in [('/usr/share/OVMF/OVMF_CODE_4M.fd', '/usr/share/OVMF/OVMF_VARS_4M.fd'),
                            ('/usr/share/OVMF/OVMF_CODE.fd', '/usr/share/OVMF/OVMF_VARS.fd')]:
            if trusted(code, False) and trusted(vars_, False):
                firmware = (Path(code), Path(vars_)); break
        if firmware is None:
            skip('trusted non-Secure-Boot OVMF firmware unavailable')
    release = 'fixture-only'
    if not fixture_only:
        for kernel in sorted(Path('/boot').glob('vmlinuz-*'), reverse=True):
            release = kernel.name.removeprefix('vmlinuz-')
            initrd = kernel.with_name('initrd.img-' + release)
            if re.fullmatch(r'[A-Za-z0-9][A-Za-z0-9.+_-]{0,127}', release) and all(
                trusted(p, False) and os.access(p, os.R_OK) and 0 < p.stat().st_size <= 256 * 1024**2
                for p in (kernel, initrd)):
                break
        else:
            skip('readable stock kernel and initramfs unavailable')
    root_uuid = str(uuid.uuid4())
    token = secrets.token_hex(24)
    with tempfile.TemporaryDirectory(prefix='sp68-uefi-') as d:
        temp = Path(d)
        ENV.update({'HOME': str(temp), 'TMPDIR': str(temp), 'MTOOLSRC': '/dev/null'})
        root = temp / 'root'; root.mkdir(mode=0o700)
        if shutil.disk_usage(temp).free < 2 * 1024**3 and not fixture_only:
            skip('2 GiB disposable workspace unavailable')
        init = build_init(temp, root, release, root_uuid, token)
        print('PASS: static x86-64 PID1 fixture built; host execution refused', flush=True)
        if fixture_only:
            return
        workspace = temp / 'SysPulse-boot-recovery-vm'; workspace.mkdir(mode=0o700)
        source_hashes = {p: sha(p) for p in (kernel, initrd, *firmware)}
        for p in (kernel, initrd):
            shutil.copyfile(p, workspace / p.name)
        result = run([sys.argv[1], '--build-grub-rescue', release, workspace, root_uuid, root_uuid,
                      'root-boot', source_hashes[kernel], source_hashes[initrd]],
                     timeout=240, input='BUILD GRUB RESCUE\n')
        print(result, flush=True)
        bundle = workspace / ('SysPulse-rescue-' + release)
        status = (bundle / 'QUALIFICATION.txt').read_text()
        assert 'EFI_IMAGE=STRUCTURE_VERIFIED_UNSIGNED\n' in status
        assert 'BOOT_TEST=NOT_RUN\n' in status and 'INSTALLATION=NOT_PERFORMED\n' in status
        expected = {kernel.name, initrd.name, 'grub.cfg.candidate', 'BOOTX64.EFI.candidate', 'QUALIFICATION.txt'}
        hashes = {}
        for line in (bundle / 'SHA256SUMS').read_text().splitlines():
            h, name = line.split('  ', 1)
            assert name in expected and name not in hashes and sha(bundle / name) == h
            hashes[name] = h
        assert set(hashes) == expected
        assert hashes[kernel.name] == source_hashes[kernel] and hashes[initrd.name] == source_hashes[initrd]
        # Place the actual reviewed artifacts at the paths referenced by the generated GRUB config.
        target = root / 'boot' / bundle.name; target.mkdir()
        for name in (kernel.name, initrd.name):
            shutil.copyfile(bundle / name, target / name)
        assert sha(init) and init.stat().st_mode & 0o111
        (root / 'etc/fstab').write_text('')
        root_image = temp / 'root.img'
        with root_image.open('xb') as f:
            f.truncate(768 * 1024**2)
        run(['/usr/sbin/mke2fs', '-q', '-t', 'ext4', '-F', '-U', root_uuid, '-d', root, root_image], timeout=90)
        # A real GPT ESP in a disposable regular file. No loop devices or mounts.
        esp = temp / 'esp.img'
        with esp.open('xb') as f:
            f.truncate(128 * 1024**2)
        run(['/usr/sbin/sfdisk', '--no-reread', '--no-tell-kernel', esp],
            input='label: gpt\nunit: sectors\n\nstart=2048, size=245760, type=U\n')
        # Bound FAT filesystem to the exact partition extent, not the GPT disk end.
        fat = f'{esp}@@1048576'
        run(['/usr/bin/mformat', '-i', fat, '-F', '-T', '245760', '::'])
        for sub in ('::/EFI', '::/EFI/BOOT'):
            run(['/usr/bin/mmd', '-i', fat, sub])
        run(['/usr/bin/mcopy', '-i', fat, bundle / 'BOOTX64.EFI.candidate', '::/EFI/BOOT/BOOTX64.EFI'])
        readback = temp / 'efi-readback.bin'
        run(['/usr/bin/mcopy', '-i', fat, '::/EFI/BOOT/BOOTX64.EFI', readback])
        assert sha(readback) == hashes['BOOTX64.EFI.candidate']
        vars_copy = temp / 'vars.fd'; shutil.copyfile(firmware[1], vars_copy)
        # Read-only regular file guest disks and ephemeral firmware variables. No host devices.
        before = {p: sha(p) for p in (root_image, esp)}
        qemu = ['/usr/bin/qemu-system-x86_64', '-machine', 'q35,accel=tcg', '-m', '1024', '-smp', '2',
                '-nodefaults', '-device', 'VGA', '-no-reboot', '-display', 'none', '-serial', 'stdio', '-monitor', 'none', '-nic', 'none',
                '-drive', f'if=pflash,format=raw,readonly=on,file={firmware[0]}',
                '-drive', f'if=pflash,format=raw,file={vars_copy}',
                '-drive', f'if=none,id=esp,format=raw,readonly=on,file={esp}',
                '-device', 'virtio-blk-pci,drive=esp,bootindex=1',
                '-drive', f'if=none,id=root,format=raw,readonly=on,file={root_image}',
                '-device', 'virtio-blk-pci,drive=root']
        output = run(qemu, timeout=200)
        assert 'SYSPULSE_UEFI_BOOT_OK ' + token in output.splitlines(), output[-4000:]
        assert all(sha(p) == h for p, h in {**before, **source_hashes}.items())
        print('PASS: actual standalone GRUB EFI → kernel → initramfs → disposable EXT4 PID1; guest shutdown; host sources and guest disks unchanged', flush=True)


if __name__ == '__main__':
    main()
