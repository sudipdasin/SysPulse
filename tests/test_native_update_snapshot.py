# SPDX-License-Identifier: GPL-3.0-or-later
"""Offline signing tests; disposable keys only, never owner signing or publication."""
import importlib.util
import os
from pathlib import Path
import subprocess
import shutil
import re
import tempfile
import unittest

ROOT=Path(__file__).resolve().parents[1]
spec=importlib.util.spec_from_file_location('snapshot',ROOT/'tools/build-native-update-snapshot.py')
m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
FIXTURE=ROOT/'native-core/tests/fixtures/signed-native'
VERSIONS=['3.0.0~native.r12+preview1','3.0.0~native.r13+preview1']
INSPECTOR=os.environ.get('SYSPULSE_TEST_INSPECTOR')
TEMPLATE=ROOT/'native-core/packaging/template'
BINARIES=('syspulse-native-preview','syspulse-native-inspect','syspulse-native-sample','syspulse-native-admin-session','syspulse-native-memory-helper','syspulse-native-package-helper','syspulse-native-update-helper')

def make_package(root, version, tag, mutate=None):
    # Disposable layout fixtures, not runnable SysPulse release candidates.
    tree=root/(tag+'-tree');shutil.copytree(TEMPLATE,tree)
    # The recovery source ZIP is intentionally private (0700 directories).
    # Normalize the package root as well as its descendants; the enclosing
    # temporary workspace remains private. Never loosen package admission.
    tree.chmod(0o755)
    control=tree/'DEBIAN/control';control.write_text(re.sub(r'^Version: .*$', 'Version: '+version,control.read_text(),flags=re.M))
    binaries=tree/'usr/bin';binaries.mkdir()
    for name in BINARIES:shutil.copyfile('/usr/bin/true',binaries/name);(binaries/name).chmod(0o755)
    for item in tree.rglob('*'):
        if item.is_dir():item.chmod(0o755)
        elif item.parent!=binaries:item.chmod(0o644)
    if mutate:mutate(tree)
    target=root/(tag+'.deb');subprocess.run(['/usr/bin/dpkg-deb','--root-owner-group','--build',str(tree),str(target)],check=True,stdout=subprocess.DEVNULL,timeout=20)
    return (version,m.digest(target),target)


class Snapshot(unittest.TestCase):
    def test_version(self):
        self.assertLess(m.version_key(VERSIONS[0]),m.version_key(VERSIONS[1]))
        for value in ('3.0.0~alpha32','3.0.0~native.r01+preview1','3.0.0~native.r0+preview1','3.0.0~native.r14+preview0','3.0.0~native.r1000000+preview1','3.0.0~native.r14+preview1/evil'):
            with self.subTest(value=value),self.assertRaises(ValueError):m.version_key(value)
    @unittest.skipIf(os.getuid()==0 or not INSPECTOR,'ordinary user and source-built inspector required')
    def test_signed_snapshot(self):
        with tempfile.TemporaryDirectory(prefix='sp-native-feed-test-') as directory:
            root=Path(directory);gnupg=root/'gpg';gnupg.mkdir(mode=0o700)
            gpg=['/usr/bin/gpg','--homedir',str(gnupg),'--batch','--no-tty']
            subprocess.run([*gpg,'--passphrase','','--quick-generate-key','SysPulse disposable test <test@example.invalid>','ed25519','sign','1d'],check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,timeout=30)
            listing=subprocess.check_output([*gpg,'--with-colons','--list-keys'],text=True)
            fingerprint=next(row.split(':')[9] for row in listing.splitlines() if row.startswith('fpr:'))
            key=root/'fixture.gpg';key.write_bytes(subprocess.check_output([*gpg,'--export',fingerprint]))
            packages=[make_package(root,v,'good'+str(i)) for i,v in enumerate(VERSIONS)]
            def inspect(entry):
                v,h,p=entry
                return subprocess.run([INSPECTOR,'--verify-native-package',str(p),v,h],capture_output=True,timeout=20)
            for entry in packages:
                result=inspect(entry);self.assertEqual(result.returncode,0,result.stderr.decode());self.assertIn(b'No authenticity',result.stdout)
            v,h,p=packages[0]
            self.assertNotEqual(inspect((v,'0'*64,p)).returncode,0)
            self.assertNotEqual(inspect((VERSIONS[1],h,p)).returncode,0)
            self.assertNotEqual(inspect(('3.0.0~native.r01+preview1',h,p)).returncode,0)
            link=root/'linked.deb';link.symlink_to(p);self.assertNotEqual(inspect((v,h,link)).returncode,0)
            fifo=root/'fifo.deb';os.mkfifo(fifo);self.assertNotEqual(inspect((v,h,fifo)).returncode,0)
            def script(tree):
                f=tree/'DEBIAN/postinst';f.write_text('#!/bin/sh\nexit 0\n');f.chmod(0o755)
            def wrongkey(tree): (tree/'usr/share/syspulse-native-preview/update-keys/alpha.gpg').write_text('wrong')
            bads=[(v,m.digest(FIXTURE/(v+'.deb')),FIXTURE/(v+'.deb')),
                  make_package(root,v,'script',script),make_package(root,v,'wrongkey',wrongkey),
                  make_package(root,v,'missing',lambda t:(t/'usr/bin/syspulse-native-inspect').unlink()),
                  make_package(root,v,'extra',lambda t:(t/'usr/bin/extra').write_text('extra')),
                  make_package(root,v,'mode',lambda t:(t/'usr/bin/syspulse-native-preview').chmod(0o777)),
                  make_package(root,v,'rootmode',lambda t:t.chmod(0o700)),
                  make_package(root,v,'oversized',lambda t:(t/'usr/bin/syspulse-native-preview').write_bytes(b'\0'*(9*1024*1024))),
                  make_package(root,v,'largecontrol',lambda t:(t/'DEBIAN/md5sums').write_bytes(b'x'*70000)),
                  make_package(root,v,'symlink',lambda t:((t/'usr/bin/syspulse-native-preview').unlink(),(t/'usr/bin/syspulse-native-preview').symlink_to('/usr/bin/true'))),
                  make_package(root,v,'hardlink',lambda t:((t/'usr/bin/syspulse-native-preview').unlink(),os.link(t/'usr/bin/syspulse-native-inspect',t/'usr/bin/syspulse-native-preview')))]
            # Policy fields may alter installed package relationships even when
            # the payload is otherwise exact. These are real constructed DEBs.
            def add_field(tree, field):
                f=tree/'DEBIAN/control';f.write_text(f.read_text()+field+'\n')
            for i, field in enumerate(('Replaces: unrelated-package','Breaks: unrelated-package','Conflicts: unrelated-package','Provides: unrelated-package','Essential: yes','Protected: yes','Pre-Depends: libc6','Multi-Arch: same')):
                bads.append(make_package(root,v,'controlpolicy'+str(i),lambda t,f=field:add_field(t,f)))
            for bad in bads:self.assertNotEqual(inspect(bad).returncode,0,bad[2].name)

            def build(entries,output='out',pin=m.digest(key)):
                return m.build(entries,root/output,fingerprint,gnupg,INSPECTOR,verification_key=key,expected_pin=pin)
            for i,bad in enumerate(bads):
                output='rejected'+str(i)
                with self.subTest(output=output),self.assertRaisesRegex(ValueError,'native package admission failed'):build([bad,packages[1]],output)
                self.assertFalse((root/output).exists())
            result=build(packages);self.assertTrue((result/'InRelease').is_file());self.assertEqual(len(list((result/'pool').iterdir())),2)
            index=(result/'Packages').read_text();self.assertEqual(index.count('Package: syspulse-native-preview'),2);self.assertIn('Suite: native\n',(result/'Release').read_text())
            self.assertIn(m.digest(result/'Packages'),(result/'Release').read_text())
            for entries,output,pin in [(packages,'out',m.digest(key)),(packages[:1],'one',m.digest(key)),([packages[0],packages[0]],'dup',m.digest(key)),(packages,'wrongpin','0'*64),([(VERSIONS[0],'0'*64,packages[0][2]),packages[1]],'badsha',m.digest(key)),([(VERSIONS[1],packages[0][1],packages[0][2]),(VERSIONS[0],packages[1][1],packages[1][2])],'identity',m.digest(key))]:
                with self.subTest(output=output),self.assertRaises(ValueError):build(entries,output,pin)
                if output!='out':self.assertFalse((root/output).exists())
            # Refuse the private key directory and wrong anchored identity before signing.
            gnupg.chmod(0o755)
            try:
                with self.assertRaisesRegex(ValueError,'private operator-owned GPG home'):build(packages,'unsafe-home')
            finally:gnupg.chmod(0o700)
            linked=root/'linked-home';linked.symlink_to(gnupg,target_is_directory=True)
            with self.assertRaisesRegex(ValueError,'private operator-owned GPG home'):m.build(packages,root/'linked-refused',fingerprint,linked,INSPECTOR,verification_key=key,expected_pin=m.digest(key))
            with self.assertRaisesRegex(ValueError,'signing fingerprint'):m.build(packages,root/'wrong-fingerprint','0'*40,gnupg,INSPECTOR,verification_key=key,expected_pin=m.digest(key))
            for rejected in ('unsafe-home','linked-refused','wrong-fingerprint'):self.assertFalse((root/rejected).exists())
            # Production CLI must reject the disposable signing key, even with correct input DEBs.
            with self.assertRaisesRegex(ValueError,'signing fingerprint'):m.build(packages,root/'production-refused',fingerprint,gnupg,INSPECTOR)
            self.assertFalse((root/'production-refused').exists())
            # Optional exact native verifier from the tested build, compiled with a TEST pin.
            # The temporary key is not written into production code or published.
            core=os.environ.get('SYSPULSE_TEST_NATIVE_CORE')
            if core:
                probe=root/'probe.cpp';probe.write_text('''#include "syspulse/native/update_check.hpp"\n#include <ctime>\n#include <iostream>\nint main(int argc,char** argv){if(argc!=4)return 2;auto r=syspulse::native::verifyNativeSnapshot(argv[1],argv[2],argv[3],"3.0.0~native.r12+preview1",std::time(nullptr));std::cout<<r.reason<<"\\n";return !(r.authenticated&&r.newer&&r.version=="3.0.0~native.r13+preview1"&&r.previousBytes>0);}\n''')
                binary=root/'probe';subprocess.run(['/usr/bin/g++','-std=c++17','-O2','-I'+str(ROOT/'native-core/include'),'-DSYSPULSE_TEST_UPDATE_PIN="'+m.digest(key)+'"',str(probe),str(ROOT/'native-core/src/update_check.cpp'),core,'-lcrypto','-ljson-c','-lext2fs','-lcom_err','-pthread','-o',str(binary)],check=True,timeout=60)
                subprocess.run([str(binary),str(key),str(result/'InRelease'),str(result/'Packages')],check=True,timeout=15)

if __name__=='__main__':unittest.main()
