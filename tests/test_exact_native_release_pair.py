#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Offline release-engineering acceptance. Never install, publish or use owner signing.
Requires two exact full review DEBs and independently recorded hashes, trusted build.
"""
import argparse, hashlib, importlib.util, os, pathlib, subprocess, tempfile
from datetime import datetime, timezone
P=pathlib.Path; ROOT=P(__file__).resolve().parents[1]
spec=importlib.util.spec_from_file_location('snapshot',ROOT/'tools/build-native-update-snapshot.py');m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)

def run(*args):
    try:return subprocess.run(list(map(str,args)),check=True,timeout=120,capture_output=True,text=True).stdout
    except subprocess.CalledProcessError as e:print(e.stderr[-6000:],flush=True);raise

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--package',action='append',nargs=3,required=True);p.add_argument('--build',type=P,required=True);a=p.parse_args()
    assert os.getuid()!=0 and len(a.package)==2
    entries=sorted(a.package,key=lambda x:m.version_key(x[0]));prev,new=entries
    inspector=a.build/'syspulse-inspect';core=a.build/'libsyspulse_native_core.a'
    assert m.version_key(prev[0])<m.version_key(new[0]);assert inspector.is_file() and core.is_file()
    with tempfile.TemporaryDirectory(prefix='syspulse-exact-pair-') as tmp:
        root=P(tmp);home=root/'key';home.mkdir(mode=0o700)
        gpg=['/usr/bin/gpg','--homedir',str(home),'--batch','--no-tty','--no-options']
        run(*gpg,'--passphrase','','--quick-generate-key','SysPulse ephemeral release fixture <fixture@example.invalid>','ed25519','sign','1d')
        fpr=next(x.split(':')[9] for x in run(*gpg,'--with-colons','--list-keys').splitlines() if x.startswith('fpr:'))
        key=root/'fixture.gpg';key.write_bytes(subprocess.check_output([*gpg,'--export',fpr],timeout=15));pin=m.digest(key)
        signed=m.build(entries,root/'feed',fpr,home,inspector,verification_key=key,expected_pin=pin)
        for v,h,f in entries:assert m.digest(signed/'pool'/(v+'.deb'))==h==m.digest(P(f))
        print('PASS exact complete package admission, two archive copies and detached/clear signature verification',flush=True)
        # A separate verifier is compiled with the ephemeral public pin. No package contains it.
        probe=root/'probe.cpp';probe.write_text(r'''#include "syspulse/native/update_check.hpp"
#include <iostream>
#include <ctime>
int main(int n,char** v){if(n!=8)return 2;auto t=static_cast<std::time_t>(std::stoll(v[5]));auto r=std::string(v[6])=="bootstrap"?syspulse::native::verifyNativeBootstrapSnapshot(v[1],v[2],v[3],v[4],t):syspulse::native::verifyNativeSnapshot(v[1],v[2],v[3],v[4],t);std::cout<<r.authenticated<<"|"<<r.newer<<"|"<<r.version<<"|"<<(!r.token.empty())<<"|"<<r.digest<<"|"<<r.previousDigest<<"|"<<r.reason<<"\n";if(std::string(v[7])!="-")std::cout<<syspulse::native::nativePayloadMatches(r,v[7])<<"\n";}
''')
        binary=root/'probe';run('/usr/bin/g++','-std=c++17','-O1','-I'+str(ROOT/'native-core/include'),'-DSYSPULSE_TEST_UPDATE_PIN="'+pin+'"',probe,ROOT/'native-core/src/update_check.cpp',core,'-lcrypto','-ljson-c','-lext2fs','-lcom_err','-pthread','-o',binary)
        now=int(datetime.now(timezone.utc).timestamp());count=0
        def verify(name,installed,expected,*,anchor=key,release=signed/'InRelease',index=signed/'Packages',clock=now,mode='update',archive='-'):
            nonlocal count
            rows=run(binary,anchor,release,index,installed,clock,mode,archive).splitlines(); fields=rows[0].split('|');assert fields[:4]==expected,(name,rows);count+=1;print('PASS',name,fields[-1],flush=True);return fields,rows
        candidate=signed/'pool'/(new[0]+'.deb')
        fields,rows=verify('upgrade with exact recovery archive',prev[0],['1','1',new[0],'1'],archive=candidate);assert fields[4:6]==[new[1],prev[1]] and rows[1]=='1'
        verify('already current',new[0],['1','0',new[0],'0'])
        verify('no downgrade','999.0.0~native.r1+preview1',['1','0',new[0],'0'])
        verify('missing installed recovery package','0.0.1~native.r1+preview1',['1','0',new[0],'0'])
        verify('bootstrap exact current candidate',new[0],['1','1',new[0],'0'],mode='bootstrap')
        verify('bootstrap rejects earlier candidate',prev[0],['1','0','','0'],mode='bootstrap')
        verify('expiry',prev[0],['0','0','','0'],clock=now+8*86400)
        verify('future metadata',prev[0],['0','0','','0'],clock=now-3600)
        verify('wrong pinned key',prev[0],['0','0','','0'],anchor=m.OWNER_KEY)
        corrupt=root/'corrupt-index';corrupt.write_bytes((signed/'Packages').read_bytes()+b'\n');verify('tampered package index',prev[0],['0','0','','0'],index=corrupt)
        corrupted=root/'corrupt-release';corrupted.write_bytes((signed/'InRelease').read_bytes().replace(b'Suite: native',b'Suite: legacy'));verify('tampered signed release',prev[0],['0','0','','0'],release=corrupted)
        changed=root/'changed.deb';changed.write_bytes(candidate.read_bytes()[:-1]+bytes([candidate.read_bytes()[-1]^1]));_,rows=verify('tampered candidate bytes',prev[0],['1','1',new[0],'1'],archive=changed);assert rows[1]=='0'
        # Independently signed wrong-channel fixture, not merely invalid signature.
        legacy=root/'wrong-channel';legacy.write_bytes((signed/'Release').read_bytes().replace(b'Suite: native',b'Suite: alpha'));wrong=root/'wrong-channel.InRelease';run(*gpg,'--local-user',fpr+'!','--digest-algo','SHA256','--output',wrong,'--clearsign',legacy);verify('valid signature, wrong channel',prev[0],['1','0','','0'],release=wrong)
        # Prove the production inspector cannot use this test anchor; signer must refuse before invocation.
        try:m.build(entries,root/'forbidden',fpr,home,inspector)
        except ValueError as e:assert 'signing fingerprint' in str(e)
        else:raise AssertionError('test signing key unexpectedly accepted for production')
        assert not (root/'forbidden').exists();print('PASS production signer refuses disposable key before signing',flush=True)
        print(f'{count} exact native verifier scenarios passed; no package installed, no published feed, temporary key deleted on exit.',flush=True)
if __name__=='__main__':main()
