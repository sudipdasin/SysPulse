#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Read-only verification of the exact published SysPulse native update channel.
No key enrollment, signing, installation, remote writes, or production authorization.
"""
import argparse
import importlib.util
import json
from pathlib import Path
import re
import ssl
import tempfile
import urllib.request
import urllib.error

ROOT=Path(__file__).resolve().parents[1]
spec=importlib.util.spec_from_file_location('release_verifier',ROOT/'tools/verify-native-release-train.py')
v=importlib.util.module_from_spec(spec);spec.loader.exec_module(v)
API='https://api.github.com/repos/sudipdasin/SysPulse'
RAW='https://raw.githubusercontent.com/sudipdasin/SysPulse/'
BRANCH='updates-native'
OID=re.compile(r'[0-9a-f]{40}',re.ASCII)
class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self,*args,**kwargs):
        raise ValueError('redirect refused')

def fetch(url,limit):
    v.require(url.startswith(API+'/') or url.startswith(RAW),'unapproved origin')
    opener=urllib.request.build_opener(NoRedirect(),urllib.request.HTTPSHandler(context=ssl.create_default_context()))
    req=urllib.request.Request(url,headers={'User-Agent':'SysPulse-release-readback/1','Accept-Encoding':'identity','Cache-Control':'no-cache'})
    with opener.open(req,timeout=20) as r:
        v.require(r.status==200 and r.geturl()==url,'unexpected HTTP response')
        v.require(r.headers.get('Content-Encoding','identity')=='identity','unexpected content encoding')
        size=r.headers.get('Content-Length')
        if size is not None:v.require(size.isdecimal() and 0<int(size)<=limit,'invalid response size')
        data=r.read(limit+1)
        v.require(0<len(data)<=limit and (size is None or len(data)==int(size)),'incomplete or oversized response')
        return data

def readback(stage,expected_commit,snapshot,previous,train,*,get=fetch,**opts):
    v.require(OID.fullmatch(expected_commit) is not None,'full expected commit SHA required')
    local=v.transition(stage,snapshot,previous,train,**opts)
    def api(path):return json.loads(get(API+path,2*1024*1024))
    def tip():
        ref=api('/git/refs/heads/'+BRANCH)
        v.require(ref['ref']=='refs/heads/'+BRANCH and ref['object']['type']=='commit','wrong reference identity')
        return ref['object']['sha']
    v.require(tip()==expected_commit,'branch tip differs from approved commit')
    commit=api('/git/commits/'+expected_commit)
    v.require(commit['sha']==expected_commit,'wrong commit identity')
    tree=commit['tree']['sha'];v.require(OID.fullmatch(tree) is not None,'invalid tree identity')
    obj=api('/git/trees/'+tree+'?recursive=1')
    v.require(obj['sha']==tree and obj['truncated'] is False,'incomplete or wrong tree')
    entries=obj['tree'];paths=[e['path'] for e in entries]
    v.require(len(paths)==len(set(paths)) and set(paths)==set(local['files'])|{'pool'},'unexpected remote tree inventory')
    for e in entries:
        if e['path']=='pool':v.require(e['type']=='tree' and e['mode']=='040000','invalid pool tree')
        else:v.require(e['type']=='blob' and e['mode']=='100644' and OID.fullmatch(e['sha']) is not None,'unsafe remote file mode')
    with tempfile.TemporaryDirectory(prefix='syspulse-feed-readback-') as tmp:
        root=Path(tmp);(root/'pool').mkdir()
        for e in entries:
            path=e['path']
            if path=='pool':continue
            limit=v.LIMIT if path.startswith('pool/') else 65536
            expected=local['files'][path]
            # Exact immutable commit and the mutable client endpoint must agree.
            data=get(RAW+expected_commit+'/'+path,limit)
            v.require(0<len(data)<=limit and v.sha(data)==expected and len(data)==e['size'],'commit bytes differ from verified snapshot')
            import hashlib
            v.require(hashlib.sha1(b'blob '+str(len(data)).encode()+b'\0'+data).hexdigest()==e['sha'],'Git blob identity mismatch')
            branch_data=get(RAW+BRANCH+'/'+path,limit)
            v.require(branch_data==data,'client endpoint differs from immutable commit')
            (root/path).write_bytes(data)
        online=v.transition(stage,root,previous,train,**opts)
        v.require(online==local,'independent remote signature/transition mismatch')
    v.require(tip()==expected_commit,'branch changed during readback')
    return {'stage':stage,'commit':expected_commit,'tree':tree,'files':online['files'],'latest':online['latest'],'expires':online['expires'],'native_endpoint_verified':True,'production_desktop_acceptance':False,'purpose':'read-only remote signed feed verification; NOT installation or authorization'}

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('stage',choices=v.STAGES);p.add_argument('commit');p.add_argument('snapshot',type=Path);p.add_argument('--previous',type=Path)
    a=p.parse_args()
    try:
        manifest=(ROOT/'release-train.json').read_bytes();v.require(v.sha(manifest) in v.TRAIN_PINS,'reviewed release train manifest mismatch')
        print(json.dumps(readback(a.stage,a.commit,a.snapshot,a.previous,json.loads(manifest)['packages']),indent=2,sort_keys=True))
    except (ValueError,OSError,KeyError,TypeError,RuntimeError,urllib.error.URLError) as e:
        p.exit(1,'Online readback rejected: '+str(e)+'\n')
if __name__=='__main__':main()
