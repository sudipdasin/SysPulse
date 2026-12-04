# SPDX-License-Identifier: GPL-3.0-or-later
import os, socket, subprocess
from pathlib import Path
assert os.getuid()==0 and Path("/proc/1/comm").read_text().strip()=="supervisord"
assert not Path("/run/systemd/system").exists()
p=Path('/tmp/sp53-extract/usr/bin/syspulse-native-admin-session')
def call(frames, invalid=False):
    a,b=socket.socketpair();a.settimeout(20)
    child=subprocess.Popen([str(p)],stdin=b,stdout=b,stderr=subprocess.PIPE,env={k:v for k,v in os.environ.items() if k!='PKEXEC_UID'})
    b.close();f=a.makefile('rb')
    try:
        assert f.readline()==b'SYSPULSE_NATIVE_ADMIN_V1\n'
        for frame in frames:
            a.sendall(frame.encode()+b'\n');line=f.readline()
            if invalid:
                assert not line;break
            rc,trunc,size=map(int,line.split());data=f.read(size).decode();assert rc==125 and trunc==0,(rc,data)
            assert 'storage' in data.lower() or 'snapshot' in data.lower(),data
            print(f'{frame.split()[0]}: {rc}; {data}')
    finally:
        f.close();a.close();code=child.wait(timeout=10)
    assert code==(2 if invalid else 0),code
call(['recover-stock-service 4:'+('a'*64),'recover-stock-service 5:'+('b'*64),'apt-autonomous-repair '+('c'*64)])
call(['recover-stock-service 0:'+('a'*64)],True)
print('PASS: three actual broker refusal responses, one invalid frame rejected; no mutation or PolicyKit claim.')
