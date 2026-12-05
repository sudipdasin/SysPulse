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
    # Use a real disposable Git repository for commit/tree/blob identities.
    # Only the HTTP transport is substituted; all GPG and package checks are real.
    online=module('verify-native-online-feed.py')
    repo=root/'feed-repo';shutil.copytree(third,repo)
    def git(*args):
        return subprocess.check_output(['/usr/bin/git','-C',str(repo),*args],stderr=subprocess.PIPE,timeout=20)
    git('init','-b','updates-native');git('add','.');git('-c','user.name=Fixture','-c','user.email=fixture@example.invalid','commit','-m','exact signed feed')
    commit=git('rev-parse','HEAD').decode().strip();tree=git('rev-parse','HEAD^{tree}').decode().strip()
    entries=[]
    for line in git('ls-tree','-r','-t','-l','HEAD').decode().splitlines():
        left,path=line.split('\t');mode,kind,oid,size=left.split();e={'path':path,'mode':mode,'type':kind,'sha':oid}
        if size!='-':e['size']=int(size)
        entries.append(e)
    refpath='/git/refs/heads/updates-native'
    def transport(url,limit):
        if url==online.API+refpath:data=json.dumps({'ref':'refs/heads/updates-native','object':{'type':'commit','sha':commit}}).encode()
        elif url==online.API+'/git/commits/'+commit:data=json.dumps({'sha':commit,'tree':{'sha':tree}}).encode()
        elif url==online.API+'/git/trees/'+tree+'?recursive=1':data=json.dumps({'sha':tree,'truncated':False,'tree':entries}).encode()
        elif url.startswith(online.RAW):
            revision,path=url[len(online.RAW):].split('/',1);data=git('show',revision+':'+path)
        else:raise ValueError('unexpected fixture URL')
        assert len(data)<=limit
        return data
    def read(get=transport,expected=commit,**kw):return online.readback('second',expected,third,second,train,get=get,**(opts|kw))
    result=read();check('immutable commit and client branch readback independently signed',result['native_endpoint_verified'] and not result['production_desktop_acceptance'] and result['commit']==commit)
    reject('online wrong commit',lambda:read(expected='0'*40))
    reject('online malformed commit',lambda:read(expected='HEAD'))
    def changed_tree(change):
        def f(url,limit):
            data=transport(url,limit)
            if '/git/trees/' in url:
                obj=json.loads(data);change(obj);data=json.dumps(obj).encode()
            return data
        return f
    reject('online truncated tree',lambda:read(changed_tree(lambda x:x.update(truncated=True))))
    reject('online unexpected tree path',lambda:read(changed_tree(lambda x:x['tree'].append({'path':'extra','type':'blob','mode':'100644','sha':'0'*40}))))
    reject('online symlink mode',lambda:read(changed_tree(lambda x:next(e for e in x['tree'] if e['path']=='Packages').update(mode='120000'))))
    reject('online incorrect Git blob SHA',lambda:read(changed_tree(lambda x:next(e for e in x['tree'] if e['path']=='Packages').update(sha='0'*40))))
    def corrupt_remote(prefix):
        return lambda url,limit: b'corrupted' if url==prefix+'Packages' else transport(url,limit)
    reject('online immutable bytes corrupted',lambda:read(corrupt_remote(online.RAW+commit+'/')))
    reject('online client endpoint stale or corrupt',lambda:read(corrupt_remote(online.RAW+online.BRANCH+'/')))
    seen=[0]
    def drift(url,limit):
        if url==online.API+refpath:
            seen[0]+=1
            if seen[0]>1:return json.dumps({'ref':'refs/heads/updates-native','object':{'type':'commit','sha':'0'*40}}).encode()
        return transport(url,limit)
    reject('online branch drift after readback',lambda:read(drift))
    reject('online expired metadata',lambda:read(now=datetime.now(timezone.utc)+timedelta(days=8)))
    reject('online production trust refuses fixture',lambda:online.readback('second',commit,third,second,train,get=transport))
    subprocess.run(['/usr/bin/gpgconf','--homedir',str(home),'--kill','gpg-agent'],check=False,capture_output=True,timeout=10)
print(f'{checks} release train checks passed; no production signatures, installation or publication')
