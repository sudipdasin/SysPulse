#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
import hashlib, importlib.util, pathlib, subprocess, tempfile, unittest, zipfile, stat
P=pathlib.Path;spec=importlib.util.spec_from_file_location('plan',P(__file__).resolve().parents[1]/'tools/plan-native-reconciliation.py');m=importlib.util.module_from_spec(spec);spec.loader.exec_module(m)
class Reconciliation(unittest.TestCase):
 def test_plan(self):
  with tempfile.TemporaryDirectory() as tmp:
   root=P(tmp);repo=root/'repo';repo.mkdir()
   def git(*args):return subprocess.check_output(['git','-C',str(repo),*args],stderr=subprocess.DEVNULL,text=True).strip()
   git('init');git('config','user.email','fixture@example.invalid');git('config','user.name','Fixture');(repo/'same').write_text('same');(repo/'changed').write_text('old');(repo/'remote-only').write_text('preserve');(repo/'conflict').symlink_to('same');git('add','.');git('commit','-m','fixture');head=git('rev-parse','HEAD');tree=git('rev-parse','HEAD^{tree}')
   z=root/'source.zip'
   with zipfile.ZipFile(z,'w') as f:
    for k,v in {'same':'same','changed':'new','added':'new','conflict':'new'}.items():f.writestr(k,v)
   h=hashlib.sha256(z.read_bytes()).hexdigest();e=m.archive_manifest(z,h);r=m.compare(e,repo,head)
   self.assertEqual(r['same'],['same']);self.assertEqual(r['changed'],['changed']);self.assertEqual(r['added'],['added']);self.assertEqual(r['path_conflicts'],['conflict']);self.assertEqual(r['remote_only_preserve'],['remote-only']);self.assertEqual(r['tree'],tree);self.assertEqual(git('rev-parse','HEAD'),head);self.assertEqual(git('status','--porcelain'),'')
   with self.assertRaises(ValueError):m.archive_manifest(z,'0'*64)
   with self.assertRaises(ValueError):m.compare(e,repo,'HEAD')
 def test_reject_paths(self):
  with tempfile.TemporaryDirectory() as tmp:
   for i,path in enumerate(('../evil','/absolute','a/.git/config','.github/workflows/test.yml','.suite_config','a/.env','a\\b')):
    z=P(tmp)/f'{i}.zip'
    with zipfile.ZipFile(z,'w') as f:f.writestr(path,'data')
    with self.subTest(path=path),self.assertRaises(ValueError):m.archive_manifest(z,hashlib.sha256(z.read_bytes()).hexdigest())
   z=P(tmp)/'symlink.zip';info=zipfile.ZipInfo('link');info.create_system=3;info.external_attr=(stat.S_IFLNK|0o777)<<16
   with zipfile.ZipFile(z,'w') as f:f.writestr(info,'outside')
   with self.assertRaises(ValueError):m.archive_manifest(z,hashlib.sha256(z.read_bytes()).hexdigest())
if __name__=='__main__':unittest.main()
