#!/usr/bin/env python3
"""Exact DEB snapshot verification with a disposable isolated key, no install or network."""
import importlib.util, json, os, shutil, subprocess, sys, tempfile
from datetime import datetime, timezone, timedelta
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
def module(name):
    s=importlib.util.spec_from_file_location(name,ROOT/'tools'/name);m=importlib.util.module_from_spec(s);s.loader.exec_module(m);return m
b=module('build-native-update-snapshot.py');v=module('verify-native-release-train.py')
assert os.getuid()!=0
inspector=Path(sys.argv[1]);train_dir=Path(sys.argv[2]).resolve() if len(sys.argv)>2 else ROOT;train=json.loads((train_dir/'release-train.json').read_text())['packages']
checks=0
def check(name, condition):
    global checks
    assert condition,name;checks+=1;print('PASS',name,flush=True)
def reject(name, fn):
    try:fn()
    except (OSError,ValueError,subprocess.SubprocessError):check(name,True)
    else:raise AssertionError(name)
with tempfile.TemporaryDirectory(prefix='sp-r113-release-hardening-') as t:
    root=Path(t);home=root/'gpg';home.mkdir(mode=0o700)
    gpg=['/usr/bin/gpg','--no-options','--homedir',str(home),'--batch','--no-tty']
    subprocess.run(gpg+['--passphrase','','--quick-generate-key','SysPulse isolated fixture <fixture@example.invalid>','ed25519','sign','1d'],check=True,capture_output=True,timeout=30)
    fpr=next(x.split(':')[9] for x in subprocess.check_output(gpg+['--with-colons','--list-keys'],text=True).splitlines() if x.startswith('fpr:'))
    key=root/'fixture.gpg';key.write_bytes(subprocess.check_output(gpg+['--export',fpr]));pin=b.digest(key);opts=dict(key=key,pin=pin)
    snapshots=[]
    for i,stage in enumerate(v.STAGES):
        out=root/stage
        b.build([(e['version'],e['sha256'],train_dir/e['file']) for e in train[:i+2]],out,fpr,home,inspector,verification_key=key,expected_pin=pin)
        r=v.transition(stage,out,snapshots[-1] if snapshots else None,train,**opts)
        check('signed '+stage+' exact archive verification',r['latest']==train[i+1]['version'] and not r['published']);snapshots.append(out)
    first,second,third=snapshots
    reject('production anchor refuses disposable signature',lambda:v.transition('bootstrap',first,None,train))
    reject('missing predecessor',lambda:v.transition('first',second,None,train,**opts))
    reject('wrong predecessor stage',lambda:v.transition('second',third,first,train,**opts))
    reject('bootstrap with predecessor',lambda:v.transition('bootstrap',first,first,train,**opts))
    reject('expired candidate',lambda:v.transition('second',third,second,train,now=datetime.now(timezone.utc)+timedelta(days=8),**opts))
    reject('future metadata',lambda:v.transition('bootstrap',first,None,train,now=datetime.now(timezone.utc)-timedelta(hours=1),**opts))
    def corrupt(name,action):
        path=root/name;shutil.copytree(third,path);action(path);reject(name,lambda:v.transition('second',path,second,train,**opts))
    corrupt('tampered package',lambda p:(p/'pool'/(train[-1]['version']+'.deb')).write_bytes(b'x'))
    corrupt('tampered index',lambda p:(p/'Packages').write_bytes((p/'Packages').read_bytes()+b'\n'))
    corrupt('tampered detached signature',lambda p:(p/'Release.gpg').write_bytes(b'x'))
    corrupt('tampered clear signature',lambda p:(p/'InRelease').write_bytes(b'x'))
    corrupt('unexpected root file',lambda p:(p/'extra').write_text('x'))
    corrupt('unexpected pool file',lambda p:(p/'pool'/'extra').write_text('x'))
    corrupt('removed predecessor archive',lambda p:(p/'pool'/(train[0]['version']+'.deb')).unlink())
    def symlink(p):
        (p/'Packages').unlink();(p/'Packages').symlink_to(third/'Packages')
    corrupt('symlink index',symlink)
    def hardlink(p):
        (p/'Packages').unlink();os.link(third/'Packages',p/'Packages')
    corrupt('hardlink index',hardlink); # restore source link count for later tests
    (root/'hardlink index'/'Packages').unlink()
    corrupt('writable metadata',lambda p:(p/'Release').chmod(0o666))
    corrupt('writable pool',lambda p:(p/'pool').chmod(0o777))
    corrupt('nonregular FIFO',lambda p:((p/'Packages').unlink(),os.mkfifo(p/'Packages')))
    src=root/'atomic-src';src.mkdir();dst=root/'atomic-dest';dst.mkdir()
    reject('atomic publication refuses existing empty destination',lambda:b.publish_new_directory(src,dst));check('both directories preserved',src.is_dir() and dst.is_dir())
    dst.rmdir();b.publish_new_directory(src,dst);check('atomic publication succeeds only for absent destination',dst.is_dir() and not src.exists())
    subprocess.run(['/usr/bin/gpgconf','--homedir',str(home),'--kill','gpg-agent'],check=False,capture_output=True,timeout=10)
print(f'{checks} release train checks passed; no production signatures, installation or publication')
