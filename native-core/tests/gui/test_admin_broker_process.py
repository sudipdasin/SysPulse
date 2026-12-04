#!/usr/bin/python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Direct process contract test. No PolicyKit emulation or mutation.
import os, socket, subprocess, sys
from pathlib import Path
helper = str(Path(sys.argv[1]).resolve())
assert subprocess.run([helper],stdin=subprocess.DEVNULL,stdout=subprocess.PIPE,timeout=5).returncode == 2
for kind in (socket.SOCK_DGRAM, socket.SOCK_SEQPACKET):
    a,b=socket.socketpair(type=kind)
    try:
        with subprocess.Popen([helper],stdin=b,stdout=b,stderr=subprocess.DEVNULL) as proc:
            assert proc.wait(timeout=5)==2
    finally:
        a.close();b.close()
print('Non-stream administrator transports refused')

def connect():
    a,b=socket.socketpair();a.settimeout(15)
    proc=subprocess.Popen([helper],stdin=b,stdout=b,stderr=subprocess.DEVNULL)
    b.close();return a,proc

def line(s):
    data=b''
    while not data.endswith(b'\n'):
        b=s.recv(1)
        if not b:return data
        data+=b
        assert len(data)<128
    return data

def result(s):
    status,truncated,size=map(int,line(s).split());assert 0<=status<=255 and truncated in (0,1) and 0<=size<=65536
    data=b''
    while len(data)<size:
        part=s.recv(size-len(data));assert part;data+=part
    return status,data

s,p=connect()
if os.geteuid()!=0:
    assert line(s)==b'' and p.wait(timeout=5)==2
    s.close();print('Ordinary-account direct broker startup refused');sys.exit(0)
assert line(s)==b'SYSPULSE_NATIVE_ADMIN_V1\n'
# Two read-only simulation requests over one actual root process. Do not run mutations.
for frame in (b'apt-preview-clean\n',b'apt-preview-upgrade\n'):
    s.sendall(frame);code,data=result(s);print(frame.decode().strip(), 'exit',code,'output bytes',len(data))
    assert code!=125 and code!=126 and code!=127
s.sendall(b'/bin/sh\n');assert line(s)==b'' and p.wait(timeout=5)==2;s.close()
s,p=connect();assert line(s)==b'SYSPULSE_NATIVE_ADMIN_V1\n';s.close();assert p.wait(timeout=5)==0
print('Direct root broker: two read-only simulations, invalid request rejection and EOF revocation passed (no desktop PolicyKit).')
