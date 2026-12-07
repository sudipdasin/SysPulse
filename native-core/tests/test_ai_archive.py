#!/usr/bin/env python3
import hashlib,json,pathlib,subprocess,sys,tempfile,zipfile,stat,warnings
exe=sys.argv[1]
summary={'schema':2,'suite_version':'2.0.0','synthetic_only':True,'rankings':[{'provider':'Horde','model':'Qwen/Qwen3.8-Flash-Next','attempts':2,'passes':2,'hard_failures':0}]}
base={'summary.json':json.dumps(summary).encode(),'observations.jsonl':b'{}\n','cumulative-history.jsonl':b'{}\n','cases.json':b'{}','REPORT.txt':b'not executable','ranking.csv':b'provider,model\n'}
def manifest(d):return ''.join(hashlib.sha256(v).hexdigest()+'  '+k+'\n' for k,v in d.items()).encode()
with tempfile.TemporaryDirectory() as temp:
 root=pathlib.Path(temp);n=0
 def case(label,change=None,valid=False,extra=None,raw_manifest=None):
  global n
  n+=1;d=base.copy()
  if change:change(d)
  path=root/(str(n)+'.zip')
  with zipfile.ZipFile(path,'w',zipfile.ZIP_DEFLATED) as z:
   for k,v in d.items():z.writestr(k,v)
   z.writestr('SHA256SUMS',raw_manifest if raw_manifest is not None else manifest(d))
   if extra:
    with warnings.catch_warnings():warnings.simplefilter('ignore');extra(z)
  r=subprocess.run([exe,'--ai-review-archive',str(path)],capture_output=True,text=True,timeout=10)
  assert (r.returncode==0)==valid,(label,r.returncode,r.stdout,r.stderr)
  if valid:assert '6/6' in r.stdout and 'no qualification state imported' in r.stdout and '2/2' in r.stdout
 case('valid',valid=True)
 case('bad hash',raw_manifest=b'0'*64+b'  summary.json\n')
 case('missing entry',lambda d:d.pop('cases.json'))
 case('unexpected entry',lambda d:d.update({'extra':b'x'}))
 case('path traversal',extra=lambda z:z.writestr('../escape',b'x'))
 case('duplicate',extra=lambda z:z.writestr('summary.json',b'{}'))
 case('oversize',lambda d:d.update({'REPORT.txt':b'a'*(16*1024*1024+1)}))
 case('duplicate manifest',raw_manifest=manifest(base)+manifest(base))
 case('not synthetic',lambda d:d.update({'summary.json':json.dumps({**summary,'synthetic_only':False}).encode()}))
 case('invalid counts',lambda d:d.update({'summary.json':json.dumps({**summary,'rankings':[{'provider':'Horde','model':'a','attempts':1,'passes':2,'hard_failures':0}]}).encode()}))
 case('duplicate JSON key',lambda d:d.update({'summary.json':b'{"schema":2,"schema":2}'}))
 case('wrong schema',lambda d:d.update({'summary.json':json.dumps({**summary,'schema':3}).encode()}))
 case('control character',lambda d:d.update({'summary.json':json.dumps({**summary,'rankings':[{'provider':'Horde','model':'a\nforged','attempts':1,'passes':1,'hard_failures':0}]}).encode()}))
 link=root/'link.zip';link.symlink_to(root/'1.zip');assert subprocess.run([exe,'--ai-review-archive',str(link)],capture_output=True).returncode!=0;n+=1
 parent=root/'alias';parent.symlink_to(root,target_is_directory=True);assert subprocess.run([exe,'--ai-review-archive',str(parent/'1.zip')],capture_output=True).returncode!=0;n+=1
 def symlink(z):
  info=zipfile.ZipInfo('REPORT.txt');info.create_system=3;info.external_attr=(stat.S_IFLNK|0o777)<<16;z.writestr(info,'/etc/passwd')
 case('archive link',lambda d:d.pop('REPORT.txt'),extra=symlink)
 print(f'{n}/{n} archive intake checks passed')
