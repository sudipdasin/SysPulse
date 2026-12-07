#!/usr/bin/env python3
# Real file fixtures; no upstream binaries or privileged operations.
import concurrent.futures, hashlib, os, pathlib, subprocess, sys, tempfile, time
if not __debug__:
    raise SystemExit("assertions required")
exe=sys.argv[1]
prefix=sys.argv[2:]
def run(*a):
    r=subprocess.run([exe,*prefix,*map(str,a)],capture_output=True,text=True,timeout=75)
    return r.returncode,r.stdout

def bench(i):
    start=time.monotonic()
    with tempfile.TemporaryDirectory(prefix='r143-bench-') as d:
        p=pathlib.Path(d)
        def write(n,b):
            f=p/n; f.write_bytes(b); return f
        def verify(code,text,*args):
            rc,out=run(*args); assert rc==code,(rc,out); assert text in out,(text,out); return out
        if i==1:
            f=write('image',bytes(range(256))*32768); verify(0,hashlib.sha256(f.read_bytes()).hexdigest(),'image-fingerprint',f)
            assert f.stat().st_size==8388608
            name='8 MiB fingerprint vs hashlib'
        elif i==2:
            f=write('empty',b''); verify(0,hashlib.sha256(b'').hexdigest(),'image-fingerprint',f)
            name='empty-file SHA256'
        elif i==3:
            write('one',b'abc'); write('two',b'abc'); write('three',b'xyz'); write('different size',b'longer')
            o=verify(0,'Duplicate groups: 1','duplicate-verify',p); assert 'Files hashed: 3' in o and 'Bytes read: 9' in o and '  three\n' not in o and '  two\n' in o and '  one\n' in o
            assert len(list(p.iterdir()))==4
            name='same-size distinct content and independent duplicate classification'
        elif i==4:
            f=write('a',b'ab');os.link(f,p/'b');write('c',b'ab');o=verify(0,'Hardlink aliases excluded: 1','duplicate-verify',p);assert 'Duplicate groups: 1' in o and '  b\n' not in o and '  a\n' in o
            name='hardlink exclusion and stable lexical representative'
        elif i==5:
            write('a',b'a');write('b\n\x1b\\',b'a');o=verify(0,r'b\x0a\x1b\x5c','duplicate-verify',p);assert '\x1b' not in o
            name='control-character and escape-safe reporting'
        elif i==6:
            f=write('a',b'a');(p/'link').symlink_to(f);(p/'dir').mkdir();(p/'aliasdir').symlink_to(p/'dir');os.mkfifo(p/'fifo');verify(2,'without symlinks','image-fingerprint',p/'link');verify(2,'without symlinks','duplicate-verify',p/'aliasdir');verify(2,'without symlinks','image-fingerprint',p/'fifo');verify(0,'Nonregular entries skipped: 4','duplicate-verify',p)
            name='symlinks, FIFO, nested-directory and alias rejection'
        elif i==7:
            for n in ['a','b']:
                with open(p/n,'wb') as f:f.truncate(64*1024*1024+1)
            verify(4,'Scan incomplete','duplicate-verify',p)
            with open(p/'huge','wb') as f:f.truncate(8*1024**3+1)
            verify(4,'exceeded 8 GiB','image-fingerprint',p/'huge')
            name='per-file budget fail closed'
        elif i==8:
            for n in range(5):
                with open(p/str(n),'wb') as f:f.truncate(64*1024*1024)
            verify(4,'Scan incomplete','duplicate-verify',p)
            name='256 MiB aggregate read budget fail closed'
        elif i==9:
            for n in range(4097):write(str(n),b'')
            verify(4,'enumeration incomplete','duplicate-verify',p)
            name='4096-entry bound fail closed'
        elif i==11:
            f=write('image',b'known digest');h=hashlib.sha256(f.read_bytes()).hexdigest();verify(0,'matches the supplied digest','verify-fingerprint',f,h);verify(4,'mismatch','verify-fingerprint',f,'0'*64);verify(2,'64 lowercase','verify-fingerprint',f,'x'*64);verify(2,'64 lowercase','verify-fingerprint',f,h.upper());name='independent expected digest verification'
        elif i==10:
            for n in range(150):write(f'{n:03d}-'+('a'*100),b'x')
            verify(4,'display cap','duplicate-verify',p)
            name='bounded duplicate-report output fail closed'
        elif i==12:
            f=p/'large-image';h=hashlib.sha256();block=bytes(range(256))*4096
            with f.open('wb') as stream:
                for _ in range(96):stream.write(block);h.update(block)
            verify(0,h.hexdigest(),'image-fingerprint',f);verify(0,'matches the supplied digest','verify-fingerprint',f,h.hexdigest());name='96 MiB real image streaming and independent verification'
        else:raise AssertionError(i)
    return i,name,(time.monotonic()-start)*1000
if os.getuid()==0:
    print('ordinary user required',file=sys.stderr)
    raise SystemExit(77)
with concurrent.futures.ThreadPoolExecutor(max_workers=10) as pool:
    results=list(pool.map(bench,range(1,13)))
for i,name,ms in results:print(f'PASS {i:02d} | {ms:.1f} ms | {name}')
print('12/12 real-file benchmark scenarios passed (concurrent; fixture setup included in elapsed time).')
