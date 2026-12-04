# SPDX-License-Identifier: GPL-3.0-or-later
"""Real byte-for-byte image backup and restoration with a synthetic GPT layout.
No physical device is opened; no bootability or filesystem consistency claim.
"""
import fcntl
import hashlib
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import uuid
import zlib

if os.getuid() == 0 or os.getuid() != os.geteuid():
    print('SKIP: ordinary account required')
    sys.exit(77)

size = 320 * 1024 * 1024
sectors = size // 512
last = sectors - 1

def guid(text):
    return uuid.UUID(text).bytes_le

entries = bytearray(128 * 128)
entries[:128] = struct.pack('<16s16sQQQ72s', guid('0fc63daf-8483-4772-8e79-3d69d8477de4'), guid('22222222-3333-4444-5555-666666666666'), 2048, last-33, 0, 'Fixture data'.encode('utf-16-le').ljust(72,b'\0'))
entry_crc = zlib.crc32(entries)
def header(current, alternate, table):
    raw = bytearray(struct.pack('<8sIIIIQQQQ16sQIII', b'EFI PART', 0x10000, 92, 0, 0, current, alternate, 34, last-33, guid('11111111-2222-3333-4444-555555555555'), table, 128, 128, entry_crc))
    struct.pack_into('<I', raw, 16, zlib.crc32(raw))
    return raw.ljust(512,b'\0')

def digest(p):
    h = hashlib.sha256()
    with p.open('rb') as f:
        for chunk in iter(lambda: f.read(1024*1024),b''):
            h.update(chunk)
    return h.hexdigest()

def run(args, answer, expected):
    r = subprocess.run([sys.argv[1],*map(str,args)],input=answer,text=True,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,timeout=90)
    assert r.returncode == expected, (r.returncode,r.stdout)
    return r.stdout

with tempfile.TemporaryDirectory(prefix='sp71-image-') as tmp:
    p = Path(tmp)
    src, backup, restored = [p/n for n in ('original.img','backup.img','restored.img')]
    mbr = bytearray(512)
    struct.pack_into('<B3sB3sII',mbr,446,0,b'\0\x02\0',0xee,b'\xff\xff\xff',1,last)
    mbr[510:] = b'\x55\xaa'
    with src.open('wb') as f:
        f.truncate(size)
        f.seek(0); f.write(mbr); f.write(header(1,last,2)); f.write(entries)
        f.seek(2048*512); f.write(b'SYSPULSE-DISPOSABLE-PARTITION-DATA'*4096)
        f.seek((last-32)*512); f.write(entries); f.write(header(last,1,last-32))
    sha = digest(src)
    assert run(['--backup-image',src,backup],'NO\n',1).find('Cancelled') >= 0 and not backup.exists()
    with src.open('rb') as lock:
        fcntl.flock(lock,fcntl.LOCK_EX|fcntl.LOCK_NB)
        run(['--backup-image',src,backup],'BACKUP IMAGE\n',2)
    assert not backup.exists()
    # The standard 256 MiB verified-file cap is intentionally exceeded.
    out = run(['--backup-image',src,backup],'BACKUP IMAGE\n',0)
    assert sha in out and digest(backup)==sha and backup.stat().st_size==size
    assert backup.stat().st_mode & 0o777 == 0o600
    run(['--backup-image',src,backup],'BACKUP IMAGE\n',2)
    run(['--restore-image',backup,restored,'invalid'],'RESTORE IMAGE\n',2)
    run(['--restore-image',backup,restored,'0'*64],'RESTORE IMAGE\n',4)
    assert not restored.exists()
    run(['--restore-image',backup,restored,sha],'RESTORE IMAGE\n',0)
    assert digest(src)==digest(backup)==digest(restored)==sha
    # Independently inspect both GPT headers and their entry arrays after restore.
    with restored.open('rb') as f:
        for current, alternate, table in [(1,last,2),(last,1,last-32)]:
            f.seek(current*512); raw=bytearray(f.read(512)[:92]); crc=struct.unpack_from('<I',raw,16)[0];struct.pack_into('<I',raw,16,0)
            assert raw[:8]==b'EFI PART' and zlib.crc32(raw)==crc
            assert struct.unpack_from('<QQ',raw,24)==(current,alternate)
            f.seek(table*512); assert zlib.crc32(f.read(len(entries)))==entry_crc
    # Tamper with backup after original SHA was independently retained.
    with backup.open('r+b') as f:
        f.seek(4096*512);f.write(b'X');f.flush();os.fsync(f.fileno())
    run(['--restore-image',backup,p/'tampered-output.img',sha],'RESTORE IMAGE\n',4)
    assert not (p/'tampered-output.img').exists() and digest(src)==digest(restored)==sha
    (p/'alias.img').symlink_to(src)
    run(['--backup-image',p/'alias.img',p/'alias-output.img'],'BACKUP IMAGE\n',2)
    run(['--backup-image','/dev/null',p/'device-output.img'],'BACKUP IMAGE\n',2)
    os.chmod(p,0o755)
    run(['--backup-image',src,p/'nonprivate.img'],'BACKUP IMAGE\n',2)
    os.chmod(p,0o700)
    assert not list(p.glob('.syspulse-copy-*'))
    print('PASS: 320 MiB real byte-for-byte backup and restore; two GPT CRCs and entry arrays independently checked; original unchanged; tamper, lock, symlink, device, nonprivate destination, overwrite and cancellation refused.')
    print('Original SHA256:',sha)
