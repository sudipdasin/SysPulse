#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Kill the real inspector at entry/exit of renameat2(RENAME_EXCHANGE).
No production fault-injection hooks, no host disk, no power-loss claim.
"""
import ctypes, errno, os, pathlib, platform, re, shutil, signal, stat, struct, subprocess, sys, tempfile
if os.getuid() != 0 or platform.machine() != 'x86_64':
    print('SKIP: isolated root x86-64 syscall tracing required'); sys.exit(77)
libc = ctypes.CDLL(None, use_errno=True)
libc.ptrace.restype = ctypes.c_long
libc.ptrace.argtypes = [ctypes.c_uint, ctypes.c_int, ctypes.c_void_p, ctypes.c_void_p]
def trace(request, pid, addr=0, data=0):
    result = libc.ptrace(request, pid, addr, data)
    if result == -1:
        raise OSError(ctypes.get_errno(), 'ptrace')
    return result
# Probe tracing permissions independently. Do not mask failures after qualification begins.
pid = os.fork()
if pid == 0:
    try: trace(0, 0); os._exit(0)
    except OSError: os._exit(77)
if os.waitpid(pid, 0)[1] != 0:
    print('SKIP: child tracing prohibited'); sys.exit(77)
base = pathlib.Path('/var/lib/syspulse-offline-recovery'); created = not base.exists()
if created: base.mkdir(mode=0o700)
if base.is_symlink() or base.stat().st_uid != 0 or stat.S_IMODE(base.stat().st_mode) != 0o700:
    print('SKIP: private rescue root unavailable'); sys.exit(77)
exe = str(pathlib.Path(sys.argv[1]).resolve()); checks = 0

def check(ok, label):
    global checks
    assert ok, label
    checks += 1; print('PASS:', label, flush=True)

def run(args, consent=''):
    r = subprocess.run([exe, *args], input=consent, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=90)
    print(r.stdout, flush=True); return r

def interrupted(args, consent, at_exit):
    # PTRACE_GET_SYSCALL_INFO is a kernel-provided entry/exit discriminator.
    # Only target the x86-64 renameat2 syscall, with RENAME_EXCHANGE exactly.
    with tempfile.TemporaryFile() as inp, tempfile.TemporaryFile() as out:
        inp.write(consent.encode()); inp.seek(0)
        pid = os.fork()
        if pid == 0:
            try:
                os.dup2(inp.fileno(), 0); os.dup2(out.fileno(), 1); os.dup2(out.fileno(), 2)
                trace(0, 0); os.execv(exe, [exe, *args])
            except BaseException: os._exit(126)
        reaped = False
        try:
            _, status = os.waitpid(pid, 0); assert os.WIFSTOPPED(status) and os.WSTOPSIG(status) == signal.SIGTRAP
            trace(0x4200, pid, 0, 0x100001) # EXITKILL + TRACESYSGOOD
            target = False; deliver = 0
            while True:
                trace(24, pid, 0, deliver) # PTRACE_SYSCALL
                _, status = os.waitpid(pid, 0)
                if not os.WIFSTOPPED(status):
                    reaped = True; raise AssertionError('child exited before target exchange')
                sig = os.WSTOPSIG(status); deliver = 0
                if sig != (signal.SIGTRAP | 0x80):
                    deliver = sig; continue
                buf = ctypes.create_string_buffer(128)
                trace(0x420e, pid, len(buf), ctypes.addressof(buf))
                op = buf.raw[0]
                if op == 1:
                    nr, *argv = struct.unpack_from('=7Q', buf.raw, 24)
                    target = nr == 316 and argv[4] == 2
                    if not target or at_exit: continue
                elif op == 2 and target and at_exit:
                    assert struct.unpack_from('=q', buf.raw, 24)[0] == 0, 'exchange failed before interruption'
                else: continue
                os.kill(pid, signal.SIGKILL)
                _, status = os.waitpid(pid, 0); reaped = True
                assert os.WIFSIGNALED(status) and os.WTERMSIG(status) == signal.SIGKILL
                out.seek(0); result = out.read().decode(); print(result, flush=True); return result
        finally:
            if not reaped:
                try: os.kill(pid, signal.SIGKILL); os.waitpid(pid, 0)
                except ProcessLookupError: pass

try:
    for exit_phase in (False, True):
        w = pathlib.Path(tempfile.mkdtemp(prefix='interrupt-fixture-', dir=base)); s = w/'source'; s.mkdir()
        try:
            config=s/'config'; config.write_bytes(b'healthy fixture'); (s/'removed').write_bytes(b'restored fixture')
            r=run(['--backup-offline-os-tree', str(w)], 'BACKUP OFFLINE TREE\n'); check(r.returncode==0,'real backup')
            digest=re.findall(r'Tree SHA256: ([0-9a-f]{64})',r.stdout)[-1]; backup=next(w.glob('backup-*'))
            config.write_bytes(b'bad update'); (s/'removed').unlink(); original=s.stat().st_ino
            args=['--apply-offline-os-rollback',str(w),backup.name,digest]
            report=interrupted(args,'APPLY OFFLINE ROLLBACK\n',exit_phase)
            label='after' if exit_phase else 'before'
            check('Verified offline exchange complete' not in report, f'killed {label} apply exchange, no success report')
            name=re.search(r'Transaction: (rollback-[0-9a-f]{32})',report)[1]; before=re.search(r'Before SHA256: ([0-9a-f]{64})',report)[1]; tx=w/name
            tail=[str(w),name,before,digest]; inspect=['--inspect-offline-os-rollback',*tail]; resume=['--resume-offline-os-rollback',*tail]; undo=['--undo-offline-os-rollback',*tail]
            r=run(inspect); check(r.returncode==0 and ('RESTORED ACTIVE' if exit_phase else 'ORIGINAL ACTIVE') in r.stdout, f'actual state classified {label} apply interruption')
            check((tx/'prechange/config').read_bytes()==b'bad update' and (backup/'payload/config').read_bytes()==b'healthy fixture','both independent tree copies retained')
            if not exit_phase:
                check(s.stat().st_ino==original and config.read_bytes()==b'bad update','no mutation before syscall entry')
                check(run(resume,'CANCEL\n').returncode==2,'resume requires exact consent')
                # Legacy transactions cannot be replayed because they cannot distinguish an undo.
                intent=tx/'intent'; v2=intent.read_text(); intent.write_text(v2.replace('V2','V1',1))
                check(run(resume,'RESUME OFFLINE ROLLBACK\n').returncode==2,'legacy resume refused'); intent.write_text(v2)
                check(run(resume,'RESUME OFFLINE ROLLBACK\n').returncode==0,'explicit resume completes interrupted apply')
            else:
                check(run(resume,'RESUME OFFLINE ROLLBACK\n').returncode==2,'resume after actual successful exchange refused')
            check(config.read_bytes()==b'healthy fixture' and (s/'removed').exists() and (tx/'payload').stat().st_ino==original,'recovered tree and original inode verified')
            report=interrupted(undo,'UNDO OFFLINE ROLLBACK\n',exit_phase)
            check('Verified offline exchange complete' not in report, f'killed {label} undo exchange, no success report')
            check((tx/'undo-attempt').read_text()=='SYSPULSE_OFFLINE_UNDO_V2\n','undo intent durable before exchange')
            r=run(inspect); check(r.returncode==0 and ('ORIGINAL ACTIVE' if exit_phase else 'RESTORED ACTIVE') in r.stdout, f'actual state classified {label} undo interruption')
            if not exit_phase: check(run(undo,'UNDO OFFLINE ROLLBACK\n').returncode==0,'explicit retry of interrupted undo')
            check(s.stat().st_ino==original and config.read_bytes()==b'bad update' and not(s/'removed').exists(),'original restored after undo')
            check(run(resume,'RESUME OFFLINE ROLLBACK\n').returncode==2 and run(undo,'UNDO OFFLINE ROLLBACK\n').returncode==2,'undone transaction cannot replay')
            marker=tx/'undo-attempt'; marker.write_text('corrupted')
            check(run(inspect).returncode==4 and run(resume,'RESUME OFFLINE ROLLBACK\n').returncode==4,'damaged undo record blocks mutation')
        finally: shutil.rmtree(w)
    print(f'{checks} real process-interruption assertions passed')
finally:
    if created: base.rmdir()
