#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Read-only reconciliation of a reviewed source ZIP against a pinned Git commit.
No extraction, checkout, ref write, deletion, merge, network or signing operation.
Remote-only files are preserved. All changes require separate review.
"""
import argparse, hashlib, json, os, pathlib, re, stat, subprocess, zipfile
MAX_FILE=16*1024*1024; MAX_TOTAL=128*1024*1024; MAX_ENTRIES=5000
HEX=re.compile(r'[0-9a-f]{40}')
def need(ok,msg):
    if not ok:raise ValueError(msg)
def archive_manifest(path,expected):
    need(re.fullmatch('[0-9a-f]{64}',expected),'invalid archive digest')
    path=pathlib.Path(path);need(path.is_file() and not path.is_symlink() and path.stat().st_size<=MAX_TOTAL,'unsafe archive')
    with path.open('rb') as f:
        need(hashlib.file_digest(f,'sha256').hexdigest()==expected,'source archive hash mismatch');f.seek(0)
        with zipfile.ZipFile(f) as z:
            infos=z.infolist();need(len(infos)<=MAX_ENTRIES,'too many archive members');total=0;entries={};seen=set()
            for i in infos:
                raw=i.filename.rstrip('/');parts=raw.split('/')
                need(raw and not any(x in ('','.','..','.git') for x in parts) and not any(ord(c)<32 or ord(c)==127 or c=='\\' for c in raw),'unsafe archive path')
                need(raw not in seen,'duplicate archive path');seen.add(raw)
                mode=i.external_attr>>16;kind=stat.S_IFMT(mode)
                if i.is_dir():need(kind in (0,stat.S_IFDIR),'invalid archive directory');continue
                need(kind in (0,stat.S_IFREG) and not mode&0o7000,'nonregular or privileged archive member')
                need(i.file_size<=MAX_FILE,'archive member too large');total+=i.file_size;need(total<=MAX_TOTAL,'archive too large')
                if raw.endswith('-SOURCE-SHA256.txt') or raw.endswith('/__pycache__') or '__pycache__' in parts or raw.endswith('.pyc'):continue
                # Never plan edits to automation configuration or credentials.
                need(parts[0] not in ('.github','.circleci') and not any(x=='.env' or x.startswith('.env.') or x in ('.suite_config','id_rsa','id_ed25519') for x in parts),'prohibited archive member')
                data=z.read(i);need(len(data)==i.file_size,'archive size changed');blob=hashlib.sha1(b'blob '+str(len(data)).encode()+b'\0'+data).hexdigest()
                entries[raw]={'blob':blob,'sha256':hashlib.sha256(data).hexdigest(),'bytes':len(data),'mode':'100755' if mode&0o111 else '100644'}
            for name in entries:need(not any('/'.join(name.split('/')[:j]) in entries for j in range(1,len(name.split('/')))),'file/directory collision')
            return entries

def git(repo,*args):
    return subprocess.check_output(['/usr/bin/git','-C',str(repo),*args],timeout=45,env={'PATH':'/usr/bin:/bin','LC_ALL':'C','HOME':os.path.expanduser('~'),'GIT_CONFIG_NOSYSTEM':'1','GIT_CONFIG_GLOBAL':'/dev/null','GIT_OPTIONAL_LOCKS':'0','GIT_NO_REPLACE_OBJECTS':'1'})
def compare(entries,repo,commit):
    need(HEX.fullmatch(commit),'full commit SHA required');need(git(repo,'rev-parse','--show-object-format').strip()==b'sha1','unsupported repository hash format')
    need(git(repo,'rev-parse','--verify',commit+'^{commit}').decode().strip()==commit,'commit mismatch')
    tree=git(repo,'rev-parse',commit+'^{tree}').decode().strip();old={}
    for row in git(repo,'ls-tree','-r','-z',commit).split(b'\0'):
        if not row:continue
        left,path=row.split(b'\t',1);mode,kind,blob=left.decode('ascii').split();name=path.decode('utf-8',errors='strict');old[name]={'blob':blob,'mode':mode,'type':kind}
    result={'commit':commit,'tree':tree,'same':[],'added':[],'changed':[],'remote_only_preserve':[],'path_conflicts':[]}
    for path,entry in sorted(entries.items()):
        if path not in old:
            if any('/'.join(path.split('/')[:j]) in old for j in range(1,len(path.split('/')))) or any(k.startswith(path+'/') for k in old):result['path_conflicts'].append(path)
            else:result['added'].append(path)
        elif old[path]['type']!='blob' or old[path]['mode'] not in ('100644','100755'):result['path_conflicts'].append(path)
        elif all(entry[k]==old[path][k] for k in ('blob','mode')):result['same'].append(path)
        else:result['changed'].append(path)
    result['remote_only_preserve']=sorted(set(old)-set(entries));result['counts']={k:len(v) for k,v in result.items() if isinstance(v,list)};return result

def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('archive',type=pathlib.Path);p.add_argument('sha256');p.add_argument('--repo',type=pathlib.Path);p.add_argument('--commit');a=p.parse_args()
    try:
        need(bool(a.repo)==bool(a.commit),'--repo and --commit must be supplied together');entries=archive_manifest(a.archive,a.sha256)
        result={'archive_sha256':a.sha256,'entry_count':len(entries),'entries':entries}
        if a.repo:result['comparison']=compare(entries,a.repo,a.commit)
        print(json.dumps(result,indent=2,sort_keys=True))
    except (OSError,ValueError,zipfile.BadZipFile,subprocess.SubprocessError) as e:p.exit(1,'Reconciliation refused: '+str(e)+'\n')
if __name__=='__main__':main()
