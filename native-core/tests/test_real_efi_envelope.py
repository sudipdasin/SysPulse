# SPDX-License-Identifier: GPL-3.0-or-later
"""Compile an independent PE32+ EFI fixture; never execute the fixture."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

if os.getuid() == 0 or not all(os.access(p, os.X_OK) for p in ('/usr/bin/as', '/usr/bin/ld', '/usr/bin/objdump')):
    print('SKIP: ordinary account and GNU binutils required')
    sys.exit(77)
ld = subprocess.run(['/usr/bin/ld', '-V'], text=True, capture_output=True, timeout=10, check=True)
if 'i386pep' not in ld.stdout:
    print('SKIP: x86-64 PE linker unavailable')
    sys.exit(77)
with tempfile.TemporaryDirectory(prefix='sp67-efi-') as tmp:
    p = Path(tmp)
    (p / 'entry.s').write_text('.text\n.globl entry\nentry:\n xor %eax,%eax\n ret\n')
    subprocess.run(['/usr/bin/as', '--64', str(p / 'entry.s'), '-o', str(p / 'entry.o')], check=True, timeout=10)
    subprocess.run(['/usr/bin/ld', '-mi386pep', '--subsystem', '10', '--entry', 'entry', '-o', str(p / 'probe.efi'), str(p / 'entry.o')], check=True, timeout=10)
    independent = subprocess.run(['/usr/bin/objdump', '-p', str(p / 'probe.efi')], check=True, text=True, capture_output=True, timeout=10).stdout
    assert '(PE32+)' in independent and '(EFI application)' in independent
    subprocess.run([sys.argv[1], str(p / 'probe.efi')], check=True, timeout=10)
    data = bytearray((p / 'probe.efi').read_bytes())
    pe = int.from_bytes(data[0x3c:0x40], 'little')
    data[pe + 24 + 68:pe + 24 + 70] = b'\x03\0'  # Windows console, not EFI
    (p / 'invalid.efi').write_bytes(data)
    assert subprocess.run([sys.argv[1], str(p / 'invalid.efi')], timeout=10).returncode == 1
    print('PASS: independently linked EFI application admitted; wrong subsystem refused. No execution or boot.')
