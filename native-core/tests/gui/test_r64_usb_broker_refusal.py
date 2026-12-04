#!/usr/bin/python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Run only in a disposable test environment with no USB bus. No mutation allowed.
import os, socket, subprocess, sys
from pathlib import Path
assert os.geteuid()==0 and not Path('/sys/bus/usb/devices').exists()
helper=str(Path(sys.argv[1]).resolve())
def connect():
    a,b=socket.socketpair();a.settimeout(20)
    p=subprocess.Popen([helper],stdin=b,stdout=b,stderr=subprocess.PIPE,env={'PATH':'/usr/bin:/usr/sbin','LC_ALL':'C'});b.close()
    return a,p
def line(s):
    data=b''
    while not data.endswith(b'\n'):
        b=s.recv(1)
        if not b:return data
        data+=b;assert len(data)<128
    return data
def result(s):
    code,truncated,size=map(int,line(s).split());assert 0<=size<=65536
    data=b''
    while len(data)<size:
        part=s.recv(size-len(data));assert part;data+=part
    return code,truncated,data
s,p=connect();assert line(s)==b'SYSPULSE_NATIVE_ADMIN_V1\n'
for mode in ('on','auto'):
    frame='recover-usb-power 1-2:'+('a'*64)+':'+mode+'\n'
    s.sendall(frame.encode());code,truncated,data=result(s);assert code==125 and truncated==0
    print(mode,code,data.decode())
s.sendall(b'recover-usb-power ../../sys:bad:on\n');assert line(s)==b'' and p.wait(timeout=5)==2;s.close()
s,p=connect();assert line(s)==b'SYSPULSE_NATIVE_ADMIN_V1\n';s.close();assert p.wait(timeout=5)==0
print('Actual broker refused both mode changes, invalid path, and revoked disconnected transport. No physical recovery or PolicyKit proven.')
