#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Disposable root harness: a real non-root-created socket, privileged helper
# started by this test, NOT an actual PolicyKit authentication session.
import array, os, pwd, socket, subprocess, sys
assert os.getuid()==0 and sys.argv[1]=='--disposable-test'
helper=sys.argv[2]; uid=pwd.getpwnam(sys.argv[3]).pw_uid; gid=pwd.getpwnam(sys.argv[3]).pw_gid
assert uid!=0

def connect(invoking,closed=False):
    a,b=socket.socketpair(); pid=os.fork()
    if pid==0:
        a.close();os.setgroups([]);os.setgid(gid);os.setuid(uid)
        x,y=socket.socketpair();b.sendmsg([b'x'],[(socket.SOL_SOCKET,socket.SCM_RIGHTS,array.array('i',[x.fileno(),y.fileno()]))]);x.close();y.close();b.close();os._exit(0)
    b.close();_,anc,_,_=a.recvmsg(1,socket.CMSG_SPACE(2*array.array('i').itemsize));a.close();assert os.waitpid(pid,0)[1]==0
    fds=array.array('i');fds.frombytes(anc[0][2]);x,y=map(lambda f:socket.socket(fileno=f),fds);x.settimeout(5)
    env=os.environ.copy();env.pop('PKEXEC_UID',None)
    if invoking is not None:env['PKEXEC_UID']=invoking
    if closed:x.sendall(b'apt-preview-clean\n');x.shutdown(socket.SHUT_WR)
    p=subprocess.Popen([helper],stdin=y,stdout=y,stderr=subprocess.DEVNULL,env=env);y.close();return x,p
for v in [None,'0',str(uid+1),'not-a-uid',str(uid)+'x','-1','']:
    s,p=connect(v);assert s.recv(128)==b'' and p.wait(timeout=5)==2,v;s.close()
s,p=connect(str(uid));assert s.recv(128)==b'SYSPULSE_NATIVE_ADMIN_V1\n';s.close();assert p.wait(timeout=5)==0
# Requests buffered when the client has already shut down must never be dispatched.
s,p=connect(str(uid),closed=True);assert s.recv(128)==b'SYSPULSE_NATIVE_ADMIN_V1\n';assert s.recv(128)==b'';s.close();assert p.wait(timeout=5)==0
print('PASS: seven nonroot peer identity refusals, matching peer handshake, EOF and half-closed channel revocation (synthetic root launch, not PolicyKit).')
