# SPDX-License-Identifier: GPL-3.0-or-later
import hashlib, os, pathlib, random, subprocess, sys, tempfile
exe=sys.argv[1]
if os.getuid()==0: sys.exit(77)
checks=0
def check(v,name):
    global checks
    if not v: raise AssertionError(name)
    checks+=1; print('PASS',name,flush=True)
def run(*args, consent, ok=True):
    p=subprocess.run([exe,*map(str,args)],input=consent+'\n',text=True,stdout=subprocess.PIPE,stderr=subprocess.PIPE,timeout=60)
    if (p.returncode==0)!=ok: raise AssertionError((args[0],p.returncode,p.stdout,p.stderr))
    return p.stdout
with tempfile.TemporaryDirectory(prefix='sp-delta-') as w:
    p=pathlib.Path(w); src=p/'source';src.mkdir(mode=0o700);key=p/'key';base=p/'base';target=p/'target';delta=p/'delta'; dest=p/'restore'
    run('--cloud-key-create',key,consent='CREATE KEY')
    data=random.Random(137).randbytes(8*1024*1024);(src/'data').write_bytes(data)
    run('--cloud-seal-tree',src,key,base,consent='SEAL TREE');check(base.exists(),'full base created')
    changed=data[:3*1024*1024]+b'R137'+data[3*1024*1024+4:];(src/'data').write_bytes(changed)
    run('--cloud-seal-tree',src,key,target,consent='SEAL TREE');check(target.exists(),'changed full snapshot created')
    result=run('--cloud-delta-create',base,target,key,delta,consent='CREATE DELTA');print(result.strip())
    check(delta.stat().st_size<target.stat().st_size//10,'delta below 10 percent of changed full snapshot')
    print('BYTES full=',target.stat().st_size,'delta=',delta.stat().st_size)
    run('--cloud-verify',delta,key,consent='VERIFY FILE');check(True,'delta AEAD authentication')
    target.unlink();(src/'data').unlink();src.rmdir()
    run('--cloud-delta-restore',base,delta,key,dest,consent='RESTORE DELTA');check((dest/'data').read_bytes()==changed,'exact restore without target or source')
    run('--cloud-delta-restore',base,delta,key,dest,consent='RESTORE DELTA',ok=False);check((dest/'data').read_bytes()==changed,'existing destination protected')
    bad=p/'bad';bad.write_bytes(delta.read_bytes()[:-1]+bytes([delta.read_bytes()[-1]^1]));bad.chmod(0o600)
    run('--cloud-delta-restore',base,bad,key,p/'bad-out',consent='RESTORE DELTA',ok=False);check(not (p/'bad-out').exists(),'tampered delta rejected')
    bad.write_bytes(delta.read_bytes()[:-1]);run('--cloud-delta-restore',base,bad,key,p/'short-out',consent='RESTORE DELTA',ok=False);check(not (p/'short-out').exists(),'truncated delta rejected')
    k2=p/'wrong-key';run('--cloud-key-create',k2,consent='CREATE KEY');run('--cloud-delta-restore',base,delta,k2,p/'wrong-out',consent='RESTORE DELTA',ok=False);check(not (p/'wrong-out').exists(),'wrong key rejected')
    alt=p/'alt';run('--cloud-seal-tree',dest,key,alt,consent='SEAL TREE');run('--cloud-delta-restore',alt,delta,key,p/'wrong-base',consent='RESTORE DELTA',ok=False);check(not (p/'wrong-base').exists(),'wrong authenticated base rejected')
    run('--cloud-delta-restore',base,delta,key,p/'denied',consent='NO',ok=False);check(not (p/'denied').exists(),'restore consent required')
    run('--cloud-delta-create',base,delta,key,p/'chain',consent='CREATE DELTA',ok=False);check(not (p/'chain').exists(),'delta chains rejected')
    run('--cloud-delta-restore',base,delta,key,p/'link',consent='NO',ok=False);check(not (p/'link').exists(),'no publication without consent')
    run('--cloud-restore-tree',base,key,p/'base-restored',consent='RESTORE TREE');check((p/'base-restored'/'data').read_bytes()==data,'base remains independently recoverable')
print(f'{checks} native delta checks passed')
