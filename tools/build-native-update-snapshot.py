#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Build an offline signed native-channel snapshot; never publish or install.
Use a protected owner GPG keyring, exact reviewed DEBs and their SHA256 values.
The prior installed package must remain in the feed for authenticated recovery.
"""
import argparse
import ctypes
from datetime import datetime, timedelta, timezone
from email.utils import format_datetime
import hashlib
import os
from pathlib import Path
import re
import shutil
import stat
import subprocess
import tempfile

OWNER_PIN='1d16b08d5bf50ba03cd8f294a94ef7f5259f9c5f4795a39134e9fde4b5968dc6'
OWNER_KEY=Path(__file__).resolve().parents[1]/'native-core/packaging/template/usr/share/syspulse-native-preview/update-keys/alpha.gpg'
MAX_BYTES=64*1024*1024
VERSION=re.compile(r'(0|[1-9][0-9]{0,5})\.(0|[1-9][0-9]{0,5})\.(0|[1-9][0-9]{0,5})~native\.r([1-9][0-9]{0,5})\+preview([1-9][0-9]{0,5})')

def require(condition, message):
    if not condition: raise ValueError(message)

def version_key(version):
    match=VERSION.fullmatch(version)
    require(match is not None,'invalid canonical native package version')
    return tuple(map(int,match.groups()))

def digest(path):
    with path.open('rb') as f:
        return hashlib.file_digest(f,'sha256').hexdigest()

def run(*args):
    return subprocess.check_output(args,timeout=90,env={**os.environ,'LC_ALL':'C'})

def publish_new_directory(source, destination):
    # Linux renameat2(RENAME_NOREPLACE) closes the check/rename overwrite race.
    # No fallback to a replacing rename when the kernel/filesystem refuses it.
    lib = ctypes.CDLL(None, use_errno=True)
    fn = getattr(lib, 'renameat2', None)
    require(fn is not None, 'atomic no-replace directory publication unavailable')
    fn.argtypes = [ctypes.c_int, ctypes.c_char_p, ctypes.c_int, ctypes.c_char_p, ctypes.c_uint]
    fn.restype = ctypes.c_int
    if fn(-100, os.fsencode(source), -100, os.fsencode(destination), 1):
        err = ctypes.get_errno()
        raise OSError(err, os.strerror(err))


def build(packages, output, fingerprint, gnupg_home, inspector, *, verification_key=OWNER_KEY, expected_pin=OWNER_PIN):
    # The keyword-only overrides are used only in isolated tests, never exposed by CLI.
    require(os.getuid()!=0 and os.getuid()==os.geteuid(),'run as an ordinary release operator')
    require(re.fullmatch(r'[0-9A-F]{40}',fingerprint),'full uppercase signing fingerprint required')
    require(2<=len(packages)<=16,'include 2–16 exact native packages (candidate and recovery versions)')
    output=Path(output).absolute();parent=output.parent;key=Path(verification_key)
    require(parent.is_dir() and parent.stat().st_uid==os.getuid() and not parent.stat().st_mode&0o022,'trusted operator-owned output parent required')
    require(not os.path.lexists(output),'new output directory required')
    require(key.is_file() and not key.is_symlink() and 0<key.stat().st_size<=65536 and digest(key)==expected_pin,'pinned public key mismatch')
    home=Path(gnupg_home).absolute()
    home_stat=home.lstat()
    require(stat.S_ISDIR(home_stat.st_mode) and home_stat.st_uid==os.getuid() and not home_stat.st_mode&0o077,'private operator-owned GPG home required')
    inspector=Path(inspector).absolute()
    require(inspector.is_file() and not inspector.is_symlink(),'independently trusted source-built inspector required')
    mode=inspector.stat()
    require(mode.st_uid in (0,os.getuid()) and not mode.st_mode&0o022 and stat.S_ISREG(mode.st_mode) and os.access(inspector,os.X_OK),'unsafe inspector executable')
    checked=[];seen=set()
    for version,expected,source in packages:
        order=version_key(version);require(order not in seen,'duplicate native version');seen.add(order)
        require(re.fullmatch(r'[0-9a-f]{64}',expected),'invalid expected SHA256')
        source=Path(source);require(source.is_file() and not source.is_symlink() and 0<source.stat().st_size<=MAX_BYTES,'invalid package file or size')
        checked.append((order,version,expected,source))
    with tempfile.TemporaryDirectory(prefix='.native-sign-',dir=parent) as tmp:
        work=Path(tmp);root=work/'snapshot';root.mkdir();(root/'pool').mkdir();entries=[]
        # Authenticate the signing identity BEFORE invoking the private signing key.
        # Keep the independently pinned public bytes in a private verification home.
        verifyhome=work/'verify';verifyhome.mkdir(mode=0o700);anchor=verifyhome/'pinned.gpg';shutil.copyfile(key,anchor)
        require(digest(anchor)==expected_pin,'verification anchor changed')
        records=run('/usr/bin/gpg','--homedir',str(verifyhome),'--batch','--no-options','--with-colons','--show-keys',str(anchor)).decode('ascii',errors='replace').splitlines()
        primary=0;eligible=set();pending=False
        for row in records:
            f=row.split(':')
            if f[0] in ('pub','sub'):
                primary+=f[0]=='pub'
                pending=len(f)>11 and 's' in f[11] and f[1] not in ('r','e','d','i')
            elif f[0]=='fpr':
                if pending and len(f)>9:eligible.add(f[9])
                pending=False
        require(primary==1 and fingerprint in eligible,'signing fingerprint is not an eligible signing key in the pinned public anchor')
        for _,version,expected,source in sorted(checked):
            rel=f'pool/{version}.deb';target=root/rel
            # Read at most the client limit, even if source changes while copying.
            with source.open('rb') as src,target.open('xb') as dst:
                remaining=MAX_BYTES+1
                while remaining:
                    block=src.read(min(1024*1024,remaining))
                    if not block:break
                    dst.write(block);remaining-=len(block)
            size=target.stat().st_size
            require(0<size<=MAX_BYTES and digest(target)==expected,'package digest or size mismatch')
            for field,value in [('Package','syspulse-native-preview'),('Version',version),('Architecture','amd64')]:
                require(run('/usr/bin/dpkg-deb','--field',str(target),field).decode().strip()==value,'wrong package '+field)
            # Use the same native payload gate as the updater, before any signature.
            # Never run an executable extracted from the candidate package.
            validation=subprocess.run([str(inspector),'--verify-native-package',str(target),version,expected],timeout=90,stdout=subprocess.PIPE,stderr=subprocess.PIPE,env={**os.environ,'LC_ALL':'C'})
            require(validation.returncode==0,'native package admission failed: '+validation.stderr.decode(errors='replace')[:512])
            entries.append(f'Package: syspulse-native-preview\nVersion: {version}\nArchitecture: amd64\nFilename: {rel}\nSize: {size}\nSHA256: {expected}\n')
        index=root/'Packages';index.write_text('\n'.join(entries),encoding='ascii')
        now=datetime.now(timezone.utc).replace(microsecond=0)
        release=root/'Release';release.write_text('Origin: SysPulse Community\nLabel: SysPulse\nSuite: native\nArchitectures: amd64\nDate: '+format_datetime(now,usegmt=True)+'\nValid-Until: '+format_datetime(now+timedelta(days=7),usegmt=True)+'\nSHA256:\n '+digest(index)+' '+str(index.stat().st_size)+' Packages\n',encoding='ascii')
        signer=['/usr/bin/gpg','--homedir',str(home),'--batch','--no-tty','--local-user',fingerprint+'!','--digest-algo','SHA256']
        run(*signer,'--output',str(root/'InRelease'),'--clearsign',str(release))
        run(*signer,'--output',str(root/'Release.gpg'),'--detach-sign',str(release))
        # Independent verification against the shipped public anchor, not keyring trust.
        require(digest(anchor)==expected_pin,'verification anchor changed')
        verifier=['/usr/bin/gpgv','--homedir',str(verifyhome),'--keyring',str(anchor)]
        run(*verifier,'--output',str(work/'verified-release'),str(root/'InRelease'))
        require((work/'verified-release').read_bytes()==release.read_bytes(),'clear-signed Release mismatch')
        run(*verifier,str(root/'Release.gpg'),str(release))
        for item in root.rglob('*'): item.chmod(0o755 if item.is_dir() else 0o644)
        root.chmod(0o755)
        require(not os.path.lexists(output),'output appeared during build')
        publish_new_directory(root, output)
    return output

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--package',action='append',nargs=3,metavar=('VERSION','SHA256','DEB'),required=True)
    parser.add_argument('--output',required=True,type=Path)
    parser.add_argument('--fingerprint',required=True)
    parser.add_argument('--gnupg-home',required=True,type=Path)
    parser.add_argument('--inspector',required=True,type=Path,help='Independently trusted source-built syspulse-inspect; never extracted from an untrusted package')
    args=parser.parse_args()
    try: print(build(args.package,args.output,args.fingerprint,args.gnupg_home,args.inspector))
    except (OSError,ValueError,subprocess.SubprocessError) as exc:parser.exit(1,f'Native snapshot rejected: {exc}\n')

if __name__=='__main__':main()
