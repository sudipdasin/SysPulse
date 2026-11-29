# SPDX-License-Identifier: GPL-3.0-or-later
"""Offline signing tests; disposable keys only, never owner signing or publication."""
import importlib.util
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT=Path(__file__).resolve().parents[1]
spec=importlib.util.spec_from_file_location('snapshot',ROOT/'tools/build-native-update-snapshot.py')
m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
FIXTURE=ROOT/'native-core/tests/fixtures/signed-native'
VERSIONS=['3.0.0~native.r12+preview1','3.0.0~native.r13+preview1']

class Snapshot(unittest.TestCase):
    def test_version(self):
        self.assertLess(m.version_key(VERSIONS[0]),m.version_key(VERSIONS[1]))
        for value in ('3.0.0~alpha32','3.0.0~native.r01+preview1','3.0.0~native.r0+preview1','3.0.0~native.r14+preview0','3.0.0~native.r1000000+preview1','3.0.0~native.r14+preview1/evil'):
            with self.subTest(value=value),self.assertRaises(ValueError):m.version_key(value)
    @unittest.skipIf(os.getuid()==0,'ordinary user required for signing fixture')
    def test_signed_snapshot(self):
        with tempfile.TemporaryDirectory(prefix='sp-native-feed-test-') as directory:
            root=Path(directory);gnupg=root/'gpg';gnupg.mkdir(mode=0o700)
            gpg=['/usr/bin/gpg','--homedir',str(gnupg),'--batch','--no-tty']
            subprocess.run([*gpg,'--passphrase','','--quick-generate-key','SysPulse disposable test <test@example.invalid>','ed25519','sign','1d'],check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,timeout=30)
            listing=subprocess.check_output([*gpg,'--with-colons','--list-keys'],text=True)
            fingerprint=next(row.split(':')[9] for row in listing.splitlines() if row.startswith('fpr:'))
            key=root/'fixture.gpg';key.write_bytes(subprocess.check_output([*gpg,'--export',fingerprint]))
            packages=[(v,m.digest(FIXTURE/(v+'.deb')),FIXTURE/(v+'.deb')) for v in VERSIONS]
            def build(entries,output='out',pin=m.digest(key)):
                return m.build(entries,root/output,fingerprint,gnupg,verification_key=key,expected_pin=pin)
            result=build(packages);self.assertTrue((result/'InRelease').is_file());self.assertEqual(len(list((result/'pool').iterdir())),2)
            index=(result/'Packages').read_text();self.assertEqual(index.count('Package: syspulse-native-preview'),2);self.assertIn('Suite: native\n',(result/'Release').read_text())
            self.assertIn(m.digest(result/'Packages'),(result/'Release').read_text())
            for entries,output,pin in [(packages,'out',m.digest(key)),(packages[:1],'one',m.digest(key)),([packages[0],packages[0]],'dup',m.digest(key)),(packages,'wrongpin','0'*64),([(VERSIONS[0],'0'*64,packages[0][2]),packages[1]],'badsha',m.digest(key)),([(VERSIONS[1],packages[0][1],packages[0][2]),(VERSIONS[0],packages[1][1],packages[1][2])],'identity',m.digest(key))]:
                with self.subTest(output=output),self.assertRaises(ValueError):build(entries,output,pin)
                if output!='out':self.assertFalse((root/output).exists())
            # Production CLI must reject the disposable signing key, even with correct input DEBs.
            with self.assertRaises(subprocess.CalledProcessError):m.build(packages,root/'production-refused',fingerprint,gnupg)
            self.assertFalse((root/'production-refused').exists())
            # Optional exact native verifier from the tested build, compiled with a TEST pin.
            # The temporary key is not written into production code or published.
            core=os.environ.get('SYSPULSE_TEST_NATIVE_CORE')
            if core:
                probe=root/'probe.cpp';probe.write_text('''#include "syspulse/native/update_check.hpp"\n#include <ctime>\n#include <iostream>\nint main(int argc,char** argv){if(argc!=4)return 2;auto r=syspulse::native::verifyNativeSnapshot(argv[1],argv[2],argv[3],"3.0.0~native.r12+preview1",std::time(nullptr));std::cout<<r.reason<<"\\n";return !(r.authenticated&&r.newer&&r.version=="3.0.0~native.r13+preview1"&&r.previousBytes>0);}\n''')
                binary=root/'probe';subprocess.run(['/usr/bin/g++','-std=c++17','-O2','-I'+str(ROOT/'native-core/include'),'-DSYSPULSE_TEST_UPDATE_PIN="'+m.digest(key)+'"',str(probe),str(ROOT/'native-core/src/update_check.cpp'),core,'-lcrypto','-ljson-c','-pthread','-o',str(binary)],check=True,timeout=60)
                subprocess.run([str(binary),str(key),str(result/'InRelease'),str(result/'Packages')],check=True,timeout=15)

if __name__=='__main__':unittest.main()
