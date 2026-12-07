#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
import hashlib, os, pathlib, subprocess, sys, tempfile
if os.getuid()==0: sys.exit(77)
cli=sys.argv[1]; count=0
def call(*a): return subprocess.run([cli,'--technology-operation',*map(str,a)],capture_output=True,text=True,timeout=15)
def check(ok,msg):
    global count
    count+=1
    if not ok: raise AssertionError(msg)
with tempfile.TemporaryDirectory() as t:
    d=pathlib.Path(t); img=d/'swap.img'; img.touch(mode=0o600)
    with img.open('r+b') as f: f.truncate(2*1024*1024)
    check(call('filesystem-signature',img).returncode==3,'blank unknown')
    subprocess.run(['/usr/sbin/mkswap',str(img)],check=True,capture_output=True,timeout=10)
    before=hashlib.sha256(img.read_bytes()).hexdigest(); r=call('filesystem-signature',img)
    check(r.returncode==0,r.stdout);check('Filesystem signature: swap' in r.stdout,'real libblkid swap probe');check('Signature only' in r.stdout,'scope');check(hashlib.sha256(img.read_bytes()).hexdigest()==before,'no image writes')
    sym=d/'alias';sym.symlink_to(img);check(call('filesystem-signature',sym).returncode==2,'symlink');sym.unlink();os.link(img,sym);check(call('filesystem-signature',img).returncode==2,'hardlink');sym.unlink()
    check(call('filesystem-signature','/dev/null').returncode==2,'device');check(call('filesystem-signature',d).returncode==2,'directory');check(call('filesystem-signature',str(d)+'/../'+d.name+'/swap.img').returncode==2,'traversal');check(call('filesystem-signature',d/'missing').returncode==2,'missing');check(call('filesystem-signature').returncode==2,'arity')
    tiny=d/'tiny';tiny.write_bytes(b'x');check(call('filesystem-signature',tiny).returncode==2,'small')
    huge=d/'huge';huge.touch();
    with huge.open('r+b') as f:f.truncate(8*1024**3+1)
    check(call('filesystem-signature',huge).returncode==2,'large')
    fifo=d/'fifo';os.mkfifo(fifo);check(call('filesystem-signature',fifo).returncode==2,'fifo no hang')
    r=call('journal-summary');check(r.returncode in (0,3),r.stdout);check(('coverage unknown' in r.stdout or 'inaccessible' in r.stdout or 'failed' in r.stdout or 'Entries sampled:' in r.stdout),'explicit coverage');check(call('journal-summary','extra').returncode==2,'journal arity')
print(f'{count} native upstream checks passed; journal actual status: {r.returncode}: {r.stdout.strip()}')
