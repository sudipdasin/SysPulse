#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Local HTTP protocol simulation. Never contacts a real cloud or credential store.
import socket, base64, hashlib, http.server, json, os, pathlib, re, secrets, shutil, subprocess, sys, tempfile, threading, time, urllib.parse, urllib.request
if os.getuid()==0:
    sys.exit(77)

class Provider:
    def __init__(self):
        self.code = {}; self.refresh = set(); self.access = set(); self.vault = {}; self.objects = {}; self.uploads = 0; self.renewals = 0; self.exchanges = 0
        self.quota = 10**9; self.wrong_account = False; self.deny_refresh = False; self.locked = False; self.force_401 = False; self.interrupt = False; self.corrupt = False; self.redirect = False; self.account = 'dbid:virtual-account-01'; self.bad_pkce = False; self.bad_download = False; self.download_fault = None; self.scope = None; self.deny_revoke=False; self.revocations=0; self.access_refresh={}; self.sessions={}; self.session_starts=0; self.session_appends=0; self.session_finishes=0; self.deny_append=False; self.interrupt_finish=False; self.bad_store=False
    def token(self):
        t='synthetic-access-'+secrets.token_hex(16); r='synthetic-refresh-'+secrets.token_hex(16); self.access.add(t); self.refresh.add(r); self.access_refresh[t]=r; return {'access_token':t,'refresh_token':r,'token_type':'bearer','expires_in':1, **({'scope':self.scope} if self.scope is not None else {})}
P=Provider()
class Handler(http.server.BaseHTTPRequestHandler):
    def log_message(self,*a): pass
    def reply(self,status,body=None):
        b=body if isinstance(body,bytes) else json.dumps(body or {},separators=(',',':')).encode()
        self.send_response(status); self.send_header('Content-Length',str(len(b))); self.send_header('Content-Type','application/octet-stream' if isinstance(body,bytes) else 'application/json'); self.end_headers(); self.wfile.write(b)
    def do_GET(self):
        u=urllib.parse.urlsplit(self.path); q=urllib.parse.parse_qs(u.query)
        if u.path=='/2/files/download': return self.download()
        if u.path!='/oauth2/authorize': return self.reply(404)
        assert q['client_id']==['virtual-app'] and q['response_type']==['code'] and q['token_access_type']==['offline'] and q['code_challenge_method']==['S256']; assert q['redirect_uri']==['http://127.0.0.1:53683/callback']; assert set(q['scope'][0].split())=={'account_info.read','files.content.read','files.content.write'}
        code='synthetic-code-'+secrets.token_hex(12); P.code[code]=('invalid' if P.bad_pkce else q['code_challenge'][0]); self.send_response(302);self.send_header('Location',q['redirect_uri'][0]+'?'+urllib.parse.urlencode({'code':code,'state':q['state'][0]}));self.send_header('Content-Length','0');self.end_headers()
    def download(self):
        if self.headers.get('Content-Type') or int(self.headers.get('Content-Length','0')): return self.reply(400,b'Content-Type or request body not allowed')
        token=self.headers.get('Authorization','').removeprefix('Bearer ')
        if token not in P.access: return self.reply(401)
        if P.force_401: P.force_401=False; P.access.remove(token); return self.reply(401,{'error_summary':'expired_access_token/'})
        if P.redirect: self.send_response(302); self.send_header('Location','http://127.0.0.1:53684/leak'); self.send_header('Content-Length','0'); self.end_headers(); return
        raw=self.headers.get('Dropbox-API-Arg',''); assert '\\/' not in raw
        name=json.loads(raw)['path']; assert re.fullmatch(r'/sp-[0-9a-f]{64}\.spc',name)
        if P.bad_download: return self.reply(400,b'Error: Dropbox-API-Arg invalid; sensitive-test-marker')
        if P.download_fault: return self.reply(*P.download_fault)
        if name not in P.objects: return self.reply(409,{'error_summary':'path/not_found/..','error':{'.tag':'path','path':{'.tag':'not_found'}}})
        return self.reply(200,P.objects[name]+(b'bad' if P.corrupt else b''))
    def do_POST(self):
        data=self.rfile.read(int(self.headers.get('Content-Length','0'))); path=self.path
        if path.startswith('/fixture/clear/'):
            if P.locked: return self.reply(503)
            P.vault.pop(path.rsplit('/',1)[1],None); return self.reply(200)
        if path.startswith('/fixture/keyring/'):
            if P.locked: return self.reply(503)
            ident=path.rsplit('/',1)[1]
            if data:
                P.vault[ident]=json.loads(data)
                if P.bad_store: P.vault[ident]["refresh"]="synthetic-refresh-corrupted"
                return self.reply(200)
            return self.reply(200,P.vault[ident]) if ident in P.vault else self.reply(404)
        if path=='/oauth2/token':
            q=urllib.parse.parse_qs(data.decode()); assert q['client_id']==['virtual-app']; assert 'client_secret' not in q
            if q['grant_type']==['authorization_code']:
                code=q['code'][0]; challenge=base64.urlsafe_b64encode(hashlib.sha256(q['code_verifier'][0].encode()).digest()).decode().rstrip('='); expected=P.code.pop(code,None)
                if expected!=challenge: return self.reply(400,{'error':'invalid_grant'})
                P.exchanges+=1; return self.reply(200,P.token())
            if P.deny_refresh or q['refresh_token'][0] not in P.refresh: return self.reply(400,{'error':'invalid_grant'})
            if not P.wrong_account: P.refresh.remove(q['refresh_token'][0])
            P.renewals+=1; return self.reply(200,P.token())
        token=self.headers.get('Authorization','').removeprefix('Bearer ')
        if token not in P.access: return self.reply(401)
        if path=='/2/auth/token/revoke':
            if P.deny_revoke: return self.reply(503)
            P.revocations+=1; P.refresh.discard(P.access_refresh[token]); P.access.discard(token); return self.reply(200)
        if path=='/2/users/get_current_account': return self.reply(200,{'account_id':'dbid:other-account' if P.wrong_account else P.account})
        if P.force_401: P.force_401=False; P.access.remove(token);return self.reply(401,{'error_summary':'expired_access_token/'})
        if P.redirect: self.send_response(302);self.send_header('Location','http://127.0.0.1:53684/leak');self.send_header('Content-Length','0');self.end_headers();return
        if path=='/2/users/get_space_usage': return self.reply(200,{'used':0,'allocation':{'.tag':'individual','allocated':P.quota}})
        if path.startswith('/2/files/upload_session/'):
            assert self.headers.get('Content-Type')=='application/octet-stream' and 0<len(data)<=8*1024*1024
            arg=json.loads(self.headers['Dropbox-API-Arg']); action=path.rsplit('/',1)[1]
            if action=='start':
                assert arg=={'close':False}; sid='synthetic-session-'+secrets.token_hex(16); P.sessions[sid]=bytearray(data); P.session_starts+=1; return self.reply(200,{'session_id':sid})
            cursor=arg['cursor']; sid=cursor['session_id']; buf=P.sessions.get(sid)
            if buf is None or cursor['offset']!=len(buf): return self.reply(409,{'error_summary':'lookup_failed/incorrect_offset/'})
            if action=='append_v2':
                assert arg['close'] is False
                if P.deny_append: return self.reply(503,{'error_summary':'temporarily_unavailable/'})
                buf.extend(data);P.session_appends+=1;return self.reply(200)
            if action=='finish':
                commit=arg['commit']; name=commit['path']; assert commit['mode']=='add' and commit['autorename'] is False and commit['strict_conflict'] is True
                buf.extend(data);assert hashlib.sha256(buf).hexdigest()==name[4:-4] and buf[:8]==b'SPCLD001'
                del P.sessions[sid];P.session_finishes+=1
                if name in P.objects: return self.reply(409,{'error_summary':'path/conflict/file/'})
                P.objects[name]=bytes(buf);P.uploads+=1
                if P.interrupt_finish: self.close_connection=True;return
                return self.reply(200,{'name':name})
            return self.reply(404)
        arg=json.loads(self.headers['Dropbox-API-Arg']); name=arg['path']; assert re.fullmatch(r'/sp-[0-9a-f]{64}\.spc',name)
        if path=='/2/files/download': return self.reply(400,b'Use GET for this strict fixture')
        if path=='/2/files/upload':
            if self.headers.get('Content-Type')!='application/octet-stream': return self.reply(400,{'error':'wrong upload content type'})
            assert arg['mode']=='add' and arg['autorename'] is False and arg['strict_conflict'] is True
            assert data.startswith(b'SPCLD001') and hashlib.sha256(data).hexdigest()==name[4:-4]
            if name in P.objects: return self.reply(409,{'error_summary':'path/conflict/file/'})
            P.objects[name]=data; P.uploads+=1
            if P.interrupt: self.close_connection=True;return
            return self.reply(200,{'name':name})
        return self.reply(404)

class Server(http.server.ThreadingHTTPServer): allow_reuse_address=True; daemon_threads=True
server=Server(('127.0.0.1',53684),Handler); threading.Thread(target=server.serve_forever,daemon=True).start()
exe=sys.argv[1]; checks=0

def check(condition,label):
    global checks
    if not condition: raise AssertionError(label)
    checks+=1; print('PASS',label,flush=True)

with tempfile.TemporaryDirectory(prefix='syspulse-oauth-') as root:
    root=pathlib.Path(root); runtime=root/'runtime';runtime.mkdir(mode=0o700); work=root/'work';work.mkdir(mode=0o700); env=dict(os.environ,XDG_RUNTIME_DIR=str(runtime));
    def run(args,consent,rc=0):
        p=subprocess.run([exe,*map(str,args)],input=consent+'\n',text=True,capture_output=True,env=env,timeout=180)
        if p.returncode!=rc: raise AssertionError((args,p.returncode,p.stdout,p.stderr))
        assert 'synthetic-access-' not in p.stdout+p.stderr and 'synthetic-refresh-' not in p.stdout+p.stderr and 'synthetic-code-' not in p.stdout+p.stderr
        return p.stdout
    def enroll(wrong_state=False,deny=False,existing=None):
        p=subprocess.Popen([exe,'reauthorize',existing] if existing else [exe,'connect','virtual-app'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True,env=env)
        try:
            p.stdin.write('REAUTHORIZE DROPBOX\n' if existing else 'CONNECT DROPBOX\n');p.stdin.flush()
            first=p.stdout.readline(); second=p.stdout.readline(); assert second.startswith('VIRTUAL_AUTH_URL '),(first,second)
            url=second.strip().split(' ',1)[1]; q=urllib.parse.parse_qs(urllib.parse.urlsplit(url).query)
            if existing: assert q.get('force_reapprove')==['true']
            if wrong_state:
                for suffix in ('HTTP/1.9','HTTP/1.1 EXTRA'):
                    with socket.create_connection(('127.0.0.1',53683),timeout=3) as sock:
                        sock.sendall(f'GET /callback?code=forged&state={q["state"][0]} {suffix}\r\nHost: 127.0.0.1:53683\r\n\r\n'.encode())
                        reply=sock.recv(4096)
                    check(b'400 Bad Request' in reply,'malformed callback request line rejected: '+suffix)
                try: urllib.request.urlopen('http://127.0.0.1:53683/callback?code=forged&state=wrong',timeout=4)
                except urllib.error.HTTPError as e: check(e.code==400,'wrong state callback rejected')
                check(P.exchanges==0,'wrong state caused no token exchange')
            if deny:
                try: urllib.request.urlopen('http://127.0.0.1:53683/callback?error=access_denied&state='+q['state'][0],timeout=4)
                except urllib.error.HTTPError: pass
            else: urllib.request.urlopen(url,timeout=4).read()
            p.wait(timeout=8); result=p.stdout.read(); err=p.stderr.read(); assert 'synthetic-refresh-' not in result+err and 'synthetic-access-' not in result+err
            return p.returncode,result
        finally:
            if p.poll() is None: p.kill();p.wait()
    run(['connect','virtual-app'],'NO',2); check(not P.vault,'consent refusal does not enroll')
    rc,out=enroll(deny=True);check(rc==4 and not P.vault,'provider denial stores no account')
    P.bad_pkce=True; rc,out=enroll();P.bad_pkce=False;check(rc==4 and not P.vault,'PKCE verifier mismatch refused')
    rc,out=enroll(wrong_state=True); check(rc==0,'authorization code + PKCE exchange succeeds'); profile=re.search(r'Profile ID: ([a-f0-9]{32})',out)[1]; check(P.vault[profile]['account']==P.account,'persistent credential record pins provider account identity'); check(P.exchanges==1,'only one successful initial token exchange')
    key=work/'key'; wrong=work/'wrong'; source=work/'source';source.mkdir(mode=0o700);(source/'nested').mkdir(mode=0o700);(source/'empty').mkdir(mode=0o700);(source/'note').write_bytes(b'private synthetic plaintext marker 123456');(source/'nested'/'blob').write_bytes(bytes(range(256))*1024);(source/'nested'/'empty').touch(); archive=work/'archive.spc';
    run(['key',key],'CREATE KEY');run(['key',wrong],'CREATE KEY');run(['seal',source,key,archive],'SEAL TREE'); original=archive.read_bytes(); digest=hashlib.sha256(original).hexdigest(); name='/sp-'+digest+'.spc';
    check(original[:8]==b'SPCLD001' and b'private synthetic plaintext marker' not in original,'native archive encrypted before transfer')
    old=P.vault[profile]['refresh']; P.force_401=True; run(['upload',profile,archive,key],'UPLOAD DROPBOX');check(P.renewals>=2,'automatic refresh after expired-token HTTP 401'); check(P.vault[profile]['refresh']!=old,'rotated refresh token persisted across processes');check(P.uploads==1 and P.objects[name]==original,'immutable upload and independent readback');check(key.read_bytes() not in P.objects[name],'recovery key never uploaded')
    P.bad_download=True; out=run(['upload',profile,archive,key],'UPLOAD DROPBOX',4);P.bad_download=False;check('DOWNLOAD_CLASS API_ARGUMENT' in out and 'sensitive-test-marker' not in out and P.uploads==1,'HTTP 400 is classified safely and never triggers upload')
    P.download_fault=(401,{'error_summary':'missing_scope/','error':{'.tag':'missing_scope','required_scope':'files.content.read'}});renewal=P.renewals;out=run(['upload',profile,archive,key],'UPLOAD DROPBOX',4);check(P.renewals==renewal+1 and 'REAUTHORIZE_REQUIRED' in out and 'DOWNLOAD_CLASS SCOPE_OR_PERMISSION' in out and P.uploads==1,'structured missing scope signals reauthorization without redundant refresh or upload')
    P.download_fault=(429,{'error_summary':'too_many_requests/'});renewal=P.renewals;out=run(['upload',profile,archive,key],'UPLOAD DROPBOX',4);check(P.renewals==renewal+1 and 'DOWNLOAD_CLASS RATE_LIMIT' in out and P.uploads==1,'rate limit refuses without mutation or repeated refresh')
    P.download_fault=(503,{'error_summary':'internal_error/'});out=run(['upload',profile,archive,key],'UPLOAD DROPBOX',4);check('DOWNLOAD_CLASS PROVIDER_ERROR' in out and P.uploads==1,'provider outage never mistaken for missing object')
    P.download_fault=(409,{'error_summary':'path/conflict/file/'});out=run(['upload',profile,archive,key],'UPLOAD DROPBOX',4);check(P.uploads==1,'unrelated conflict never authorizes upload');P.download_fault=None
    for status,body,classification in [(429,{'error_summary':'missing_scope/'},'RATE_LIMIT'),(503,{'error_summary':'invalid_path/'},'PROVIDER_ERROR')]:
        P.download_fault=(status,body);out=run(['upload',profile,archive,key],'UPLOAD DROPBOX',4);check('DOWNLOAD_CLASS '+classification in out and P.uploads==1,'HTTP status takes precedence over misleading error body: '+classification)
    for bad in ({'.tag':'path','path':{'.tag':'restricted_content'}},{'.tag':'other'},None):
        P.download_fault=(409,{'error_summary':'path/not_found/..','error':bad});out=run(['upload',profile,archive,key],'UPLOAD DROPBOX',4);check('QUOTA_OK' not in out and P.uploads==1,'contradictory structured not-found response blocks upload')
    P.download_fault=None

    P.quota=0;run(['upload',profile,archive,key],'UPLOAD DROPBOX');check(P.uploads==1,'duplicate upload at full quota uses exact readback');
    P.locked=True;run(['fetch',profile,work/'locked.spc',key,digest],'FETCH DROPBOX',4);P.locked=False;check(not (work/'locked.spc').exists(),'locked keyring fails closed')
    P.deny_refresh=True;run(['fetch',profile,work/'revoked.spc',key,digest],'FETCH DROPBOX',4);P.deny_refresh=False;check(not (work/'revoked.spc').exists(),'revoked refresh token refuses restore')
    old=P.vault[profile]['refresh'];P.wrong_account=True;run(['fetch',profile,work/'other.spc',key,digest],'FETCH DROPBOX',4);P.wrong_account=False;check(P.vault[profile]['refresh']==old and not (work/'other.spc').exists(),'wrong refreshed account rejected without saving replacement token')
    P.redirect=True;run(['fetch',profile,work/'redirect.spc',key,digest],'FETCH DROPBOX',4);P.redirect=False;check(not (work/'redirect.spc').exists(),'HTTP redirect not followed')
    P.corrupt=True;run(['fetch',profile,work/'corrupt.spc',key,digest],'FETCH DROPBOX',4);P.corrupt=False;check(not (work/'corrupt.spc').exists(),'corrupt ciphertext rejected without publication')
    run(['fetch',profile,work/'wrongkey.spc',wrong,digest],'FETCH DROPBOX',4);check(not (work/'wrongkey.spc').exists(),'wrong recovery key rejected')
    P.objects.pop(name);run(['fetch',profile,work/'missing.spc',key,digest],'FETCH DROPBOX',4);check(not (work/'missing.spc').exists(),'missing remote object rejected');P.objects[name]=original
    (source/'note').write_text('second synthetic version'); second=work/'second.spc';run(['seal',source,key,second],'SEAL TREE'); secondhash=hashlib.sha256(second.read_bytes()).hexdigest();run(['upload',profile,second,key],'UPLOAD DROPBOX',4);check(P.uploads==1,'insufficient quota blocks new object')
    P.quota=10**9;P.interrupt=True;run(['upload',profile,second,key],'UPLOAD DROPBOX',4);P.interrupt=False;check(P.uploads==2,'simulated connection loss after remote commit');P.quota=0;run(['upload',profile,second,key],'UPLOAD DROPBOX');check(P.uploads==2,'retry verifies committed object without duplicate or quota')
    expected={str(p.relative_to(source)):p.read_bytes() if p.is_file() else None for p in source.rglob('*')};shutil.rmtree(source);archive.unlink();second.unlink();check(not source.exists() and not second.exists(),'original source and both local archives removed before recovery')
    fetched=work/'fetched.spc';run(['fetch',profile,fetched,key,secondhash],'FETCH DROPBOX');check(hashlib.sha256(fetched.read_bytes()).hexdigest()==secondhash,'fresh-process independent remote download matches pinned digest')
    recovered=work/'recovered';run(['restore',fetched,key,recovered],'RESTORE TREE');actual={str(p.relative_to(recovered)):p.read_bytes() if p.is_file() else None for p in recovered.rglob('*')};check(actual==expected,'complete nested directory and binary data restored exactly');run(['restore',fetched,key,recovered],'RESTORE TREE',4);check(actual==expected,'existing destination overwrite refused')
    check(len(P.objects)==2 and len(P.vault)==1,'two distinct snapshots and one persistent account')
    P.scope='account_info.read'; old=P.vault[profile]['refresh']; out=run(['fetch',profile,work/'scope-refused.spc',key,secondhash],'FETCH DROPBOX',4);check('REAUTHORIZE_REQUIRED' in out and P.vault[profile]['refresh']==old and not (work/'scope-refused.spc').exists(),'explicit reduced OAuth scope refused before persistence or transfer')
    P.refresh.add(old); P.scope='files.content.write account_info.read files.content.read'; out=run(['fetch',profile,work/'scope-ok.spc',key,secondhash],'FETCH DROPBOX');check('SCOPES_OK' in out,'complete OAuth scope response accepted')
    profiles=work/'profiles'; profiles.mkdir(mode=0o700); store=work/'scheduled'; store.mkdir(mode=0o700); lp=profiles/'daily'
    run(['local-create',lp,recovered,key,store,24],'ENABLE LOCAL BACKUP')
    run(['scheduled-enroll',lp,profile],'NO',2);check(not (profiles/'daily.dropbox').exists(),'recurring grant requires explicit consent')
    P.quota=10**9;out=run(['scheduled-enroll',lp,profile],'ENABLE DROPBOX SCHEDULE');pins=re.search(r'Profile SHA256: ([a-f0-9]{64}) Grant SHA256: ([a-f0-9]{64})',out).groups();check(len(pins)==2,'recurring grant pins profile and identity')
    args=['scheduled-run',lp,*pins]; run(['scheduled-run',lp,'0'*64,pins[1]],'',4);check(not list(store.iterdir()),'wrong timer profile pin refused before local backup')
    run(['local-pause',lp],'PAUSE LOCAL BACKUP');n=P.uploads;run(args,'');check(P.uploads==n and not list(store.iterdir()),'paused recurring grant performs no backup or upload');run(['local-resume',lp],'RESUME LOCAL BACKUP')
    P.quota=0;run(args,'',4);check(len(list(store.glob('*.spc')))==1 and P.uploads==n,'quota failure retains due local archive without cloud receipt')
    P.quota=10**9;P.interrupt=True;run(args,'',4);P.interrupt=False;check(P.uploads==n+1 and not list(profiles.glob('*.dropbox-receipt-*')),'interrupted recurring upload retains local archive and no success receipt')
    P.quota=0;run(args,'');check(P.uploads==n+1 and len(list(profiles.glob('*.dropbox-receipt-*')))==1,'recurring retry authenticates already committed remote object at full quota')
    run(args,'');check(P.uploads==n+1 and len(list(store.glob('*.spc')))==1,'repeat recurring run does not create duplicate archive or upload')
    scheduled=next(store.glob('*.spc')); sh=hashlib.sha256(scheduled.read_bytes()).hexdigest(); remote_name='/sp-'+sh+'.spc'
    run(['scheduled-verify',lp],'NO',2);check(P.uploads==n+1,'remote verification requires consent and never uploads')
    run(['scheduled-verify',lp],'VERIFY DROPBOX BACKUP');check(P.uploads==n+1,'current scheduled backup authenticates at full quota')
    blob=P.objects.pop(remote_name);run(['scheduled-verify',lp],'VERIFY DROPBOX BACKUP',4);check(P.uploads==n+1 and remote_name not in P.objects,'missing remote backup refused without recreation');P.objects[remote_name]=blob
    P.corrupt=True;run(['scheduled-verify',lp],'VERIFY DROPBOX BACKUP',4);P.corrupt=False;check(P.uploads==n+1,'corrupted remote backup refused without upload')
    local=scheduled.read_bytes();scheduled.unlink(); moved=work/'temporarily-moved-source'; recovered.rename(moved)
    run(['scheduled-verify',lp],'VERIFY DROPBOX BACKUP');check(not scheduled.exists() and not recovered.exists() and P.uploads==n+1,'remote verification succeeds without source or local ciphertext and publishes no file');moved.rename(recovered);scheduled.write_bytes(local);scheduled.chmod(0o600)
    receipt=next(profiles.glob('*.dropbox-receipt-*')); record=receipt.read_bytes(); receipt.write_bytes(record+b'tampered'); renewals=P.renewals; run(['scheduled-verify',lp],'VERIFY DROPBOX BACKUP',4);check(P.renewals==renewals and P.uploads==n+1,'tampered historical receipt refused before OAuth or transfer');receipt.write_bytes(record)
    P.locked=True;run(['scheduled-verify',lp],'VERIFY DROPBOX BACKUP',4);P.locked=False;check(P.uploads==n+1,'locked keyring refuses current remote verification')
    run(['scheduled-revoke',lp],'REVOKE DROPBOX SCHEDULE');run(args,'',4);check(P.uploads==n+1 and len(list(store.glob('*.spc')))==1,'revoked grant prevents old timer and retains recovery data')
    out=run(['scheduled-enroll',lp,profile],'ENABLE DROPBOX SCHEDULE');newpins=re.search(r'Profile SHA256: ([a-f0-9]{64}) Grant SHA256: ([a-f0-9]{64})',out).groups();run(args,'',4);check(newpins[1]!=pins[1],'reenrollment invalidates stale timer pin')
    timer=work/'timer';run(['scheduled-timer',lp,timer],'NO',2);check(not timer.exists(),'timer export requires separate consent');run(['scheduled-timer',lp,timer],'EXPORT DROPBOX TIMER');svc=next(timer.glob('*.service')).read_text();tmr=next(timer.glob('*.timer')).read_text();check('--dropbox-scheduled-run' in svc and all(x in svc for x in newpins) and 'NoNewPrivileges=yes' in svc and 'Persistent=true' in tmr and profile not in svc,'timer export binds profile and grant without tokens or credential identifiers');run(['scheduled-timer',lp,timer],'EXPORT DROPBOX TIMER',4);check(len(list(timer.iterdir()))==2,'timer refuses existing export destination')
    original_account=P.vault[profile]['account'];P.vault[profile]['account']='dbid:changed';run(['scheduled-run',lp,*newpins],'',4);P.vault[profile]['account']=original_account;check(P.uploads==n+1,'modified keyring account refused by recurring identity pin')
    scheduled_archive=next(store.glob('*.spc')); scheduled_hash=hashlib.sha256(scheduled_archive.read_bytes()).hexdigest(); scheduled_archive.unlink(); scheduled_fetch=work/'scheduled-fetched.spc';run(['fetch',profile,scheduled_fetch,key,scheduled_hash],'FETCH DROPBOX');check(hashlib.sha256(scheduled_fetch.read_bytes()).hexdigest()==scheduled_hash,'scheduled snapshot fetched independently after local archive removal');scheduled_restore=work/'scheduled-restored';run(['restore',scheduled_fetch,key,scheduled_restore],'RESTORE TREE');check({str(p.relative_to(scheduled_restore)):p.read_bytes() if p.is_file() else None for p in scheduled_restore.rglob('*')}==expected,'scheduled snapshot restores complete directory from virtual cloud')
    run(['reauthorize',profile],'NO',2); old=P.vault[profile].copy();rc,out=enroll(deny=True,existing=profile);check(rc==4 and P.vault[profile]==old,'declined reauthorization preserves original credential')
    P.wrong_account=True;rc,out=enroll(existing=profile);P.wrong_account=False;check(rc==4 and P.vault[profile]==old,'reauthorization rejects different account without replacing credential')
    P.scope='account_info.read';rc,out=enroll(existing=profile);P.scope=None;check(rc==4 and P.vault[profile]==old,'reauthorization rejects insufficient scopes')
    rc,out=enroll(existing=profile);check(rc==0 and P.vault[profile]['refresh']!=old['refresh'] and P.vault[profile]['account']==old['account'],'same-account reauthorization preserves profile identity and renews credential')
    # New recurring grant has not yet acquired a receipt. Test with manual restore.
    run(['fetch',profile,work/'reauth.spc',key,scheduled_hash],'FETCH DROPBOX');check(P.uploads==n+1,'same-account reauthorization restores without creating remote copies')
    run(['disconnect',profile],'NO',2);check(profile in P.vault and P.revocations==0,'disconnect requires explicit consent')
    P.deny_revoke=True;run(['disconnect',profile],'DISCONNECT DROPBOX',4);P.deny_revoke=False;check(profile in P.vault and P.revocations==0,'failed provider revocation retains credential for retry')
    before=P.objects.copy();run(['disconnect',profile],'DISCONNECT DROPBOX');check(profile not in P.vault and P.revocations==1 and P.objects==before,'disconnect revokes provider grant and clears keyring without deleting backups')
    run(['scheduled-verify',lp],'VERIFY DROPBOX BACKUP',4);run(['fetch',profile,work/'disconnected.spc',key,scheduled_hash],'FETCH DROPBOX',4);check(not (work/'disconnected.spc').exists() and P.objects==before,'disconnected profile cannot restore or verify remotely')
    P.quota=10**9;rc,out=enroll();assert rc==0; backlogprof=re.search(r'Profile ID: ([a-f0-9]{32})',out)[1]
    bsrc=work/'backlog-source';bsrc.mkdir(mode=0o700);bst=work/'backlog-store';bst.mkdir(mode=0o700);bp=profiles/'backlog'
    run(['local-create',bp,bsrc,key,bst,24],'ENABLE LOCAL BACKUP')
    out=run(['scheduled-enroll',bp,backlogprof],'ENABLE DROPBOX SCHEDULE');bpins=re.search(r'Profile SHA256: ([a-f0-9]{64}) Grant SHA256: ([a-f0-9]{64})',out).groups()
    bargs=['scheduled-run',bp,*bpins];items=[];now=int(time.time())
    before_status=P.renewals;out=run(['scheduled-status',bp],'');check('Historical receipts: 0 Pending: 0' in out and P.renewals==before_status,'empty inventory is offline and accurate')
    for i in range(6):
        (bsrc/'version.txt').write_text(f'synthetic version {i}'); oid=f'{i+1:032x}';obj='sp-'+oid+'.spc';arc=bst/obj
        run(['seal',bsrc,key,arc],'SEAL TREE');digest=hashlib.sha256(arc.read_bytes()).hexdigest();receipt=profiles/('backlog.receipt-'+oid);record=f'SPRECEIPT1\n{now-60+i}\n{obj}\n{digest}\n';receipt.write_text(record);receipt.chmod(0o600);items.append((arc,digest,receipt,record))
    names=['/sp-'+x[1]+'.spc' for x in items]; n=P.uploads; renewal=P.renewals
    out=run(['scheduled-status',bp],'');check('Historical receipts: 0 Pending: 6' in out and all(x[1] in out for x in items) and P.renewals==renewal and backlogprof not in out,'offline inventory enumerates pending snapshots without credentials')
    run(['scheduled-verify',bp,items[0][1]],'VERIFY DROPBOX BACKUP',4);check(P.renewals==renewal,'pending unreceipted snapshot cannot be remotely certified')
    late=items[2][0].read_bytes();items[2][0].write_bytes(late+b'corrupt');run(bargs,'',4);items[2][0].write_bytes(late);check(P.uploads==n and P.renewals==renewal,'damaged third archive blocks entire first batch before network')
    items[0][2].write_text(items[0][3]+'bad');run(bargs,'',4);items[0][2].write_text(items[0][3]);check(P.uploads==n and P.renewals==renewal,'malformed older local receipt refuses entire backlog before network')
    items[-1][2].write_text(items[-1][3].replace(str(now-55),str(now+3600)));run(bargs,'',4);items[-1][2].write_text(items[-1][3]);check(P.uploads==n and P.renewals==renewal,'future-dated backlog refuses before network')
    run(['local-pause',bp],'PAUSE LOCAL BACKUP');run(bargs,'');run(['local-resume',bp],'RESUME LOCAL BACKUP');check(P.uploads==n and P.renewals==renewal,'pause prevents all backlog transfers')
    oldbytes=items[0][0].read_bytes();items[0][0].unlink();run(bargs,'',4);items[0][0].write_bytes(oldbytes);items[0][0].chmod(0o600);check(P.uploads==n and P.renewals==renewal,'missing oldest unprotected archive fails before network')
    items[0][0].write_bytes(oldbytes+b'corrupt');run(bargs,'',4);items[0][0].write_bytes(oldbytes);check(P.uploads==n and P.renewals==renewal,'tampered oldest pending archive fails before network')
    P.quota=0;run(bargs,'',4);check(P.uploads==n and len(list(bst.glob('*.spc')))==6,'full quota preserves all offline snapshots')
    P.quota=10**9;P.interrupt=True;run(bargs,'',4);P.interrupt=False;check(P.uploads==n+1 and names[0] in P.objects and names[1] not in P.objects,'lost response commits only oldest pending snapshot')
    out=run(bargs,'',4);check('bounded transfer batch exhausted' in out and P.uploads==n+4 and all(x in P.objects for x in names[:4]) and all(x not in P.objects for x in names[4:]),'four-item per-run bound with oldest-first retry and no duplicate')
    check(len(list(profiles.glob('backlog.dropbox-receipt-*')))==4 and len(list(bst.glob('*.spc')))==6,'batch deferral records exactly four receipts without creating new local snapshot')
    renewal=P.renewals;out=run(['scheduled-status',bp],'');check('Historical receipts: 4 Pending: 2' in out and P.renewals==renewal,'partial backlog inventory distinguishes pending and historical receipts')
    run(['local-pause',bp],'PAUSE LOCAL BACKUP');out=run(['scheduled-status',bp],'');run(['local-resume',bp],'RESUME LOCAL BACKUP');check('Schedule: PAUSED' in out and P.renewals==renewal,'offline inventory reports paused state')
    run(bargs,'');check(P.uploads==n+6 and [x for x in P.objects if x in names]==names and len(list(profiles.glob('backlog.dropbox-receipt-*')))==6,'next invocation drains remaining snapshots in chronological order')
    oldreceipt=sorted(profiles.glob('backlog.dropbox-receipt-*'))[0];record=oldreceipt.read_bytes();oldreceipt.write_bytes(record+b'bad');renewal=P.renewals;run(bargs,'',4);oldreceipt.write_bytes(record);check(P.renewals==renewal and P.uploads==n+6,'corrupted old cloud receipt refuses before OAuth even with valid latest receipt')
    run(bargs,'');check(P.uploads==n+6 and len(list(bst.glob('*.spc')))==6,'fully drained backlog is idempotent')
    renewal=P.renewals;out=run(['scheduled-status',bp],'');check('Historical receipts: 6 Pending: 0' in out and 'current remote availability not verified' in out and P.renewals==renewal,'drained inventory never claims current remote availability')
    oldreceipt=sorted(profiles.glob('backlog.dropbox-receipt-*'))[0];record=oldreceipt.read_bytes();oldreceipt.write_bytes(record+b'bad');out=run(['scheduled-status',bp],'',4);oldreceipt.write_bytes(record);check('SNAPSHOT ' not in out and P.renewals==renewal,'damaged receipt refuses entire inventory without partial certification')
    for badhash in ('not-a-hash','f'*64):
        run(['scheduled-verify',bp,badhash],'VERIFY DROPBOX BACKUP',4)
        check(P.renewals==renewal,'unknown or invalid historical selector refused offline')
    items[0][0].unlink();run(['scheduled-verify',bp,items[0][1]],'VERIFY DROPBOX BACKUP');check(P.uploads==n+6,'historical snapshot independently authenticated without local archive')
    blob=P.objects.pop(names[0]);run(['scheduled-verify',bp,items[0][1]],'VERIFY DROPBOX BACKUP',4);P.objects[names[0]]=blob;check(P.uploads==n+6,'missing historical remote object is not recreated')
    fetched=work/'oldest-fetched.spc';run(['fetch',backlogprof,fetched,key,items[0][1]],'FETCH DROPBOX');dest=work/'oldest-restored';run(['restore',fetched,key,dest],'RESTORE TREE');check((dest/'version.txt').read_text()=='synthetic version 0','oldest reconciled snapshot remains independently recoverable')
    # R132: direct historical restoration from the account-bound receipt, no local archive.
    rh=items[0][1]; remote_name=names[0]; dest=work/'direct-restored'; renewal=P.renewals; uploads=P.uploads
    run(['scheduled-restore',bp,rh,dest],'NO',2);check(not dest.exists() and P.renewals==renewal,'direct restore requires explicit consent before credentials')
    run(['scheduled-restore',bp,'f'*64,dest],'RESTORE DROPBOX BACKUP',4);check(not dest.exists() and P.renewals==renewal,'unknown snapshot refuses offline')
    dest.mkdir(mode=0o700); (dest/'keep').write_text('keep');run(['scheduled-restore',bp,rh,dest],'RESTORE DROPBOX BACKUP',4);check((dest/'keep').read_text()=='keep' and P.renewals==renewal,'existing destination never overwritten and no network')
    shutil.rmtree(dest); unsafe=work/'unsafe';unsafe.mkdir(mode=0o755);run(['scheduled-restore',bp,rh,unsafe/'restore'],'RESTORE DROPBOX BACKUP',4);check(not (unsafe/'restore').exists() and P.renewals==renewal,'nonprivate destination refused before network')
    link=work/'destlink';link.symlink_to(unsafe,target_is_directory=True);run(['scheduled-restore',bp,rh,link/'restore'],'RESTORE DROPBOX BACKUP',4);check(not (unsafe/'restore').exists() and P.renewals==renewal,'symlink destination refused before network')
    oldreceipt=sorted(profiles.glob('backlog.dropbox-receipt-*'))[-1];record=oldreceipt.read_bytes();oldreceipt.write_bytes(record+b'bad');run(['scheduled-restore',bp,rh,dest],'RESTORE DROPBOX BACKUP',4);run(['scheduled-verify',bp,rh],'VERIFY DROPBOX BACKUP',4);oldreceipt.write_bytes(record);check(P.renewals==renewal and not dest.exists(),'damaged unrelated receipt blocks selected verification and restore before network')
    marker=profiles/'backlog.paused';marker.write_text('bad');marker.chmod(0o600);run(['scheduled-restore',bp,rh,dest],'RESTORE DROPBOX BACKUP',4);marker.unlink();check(P.renewals==renewal and not dest.exists(),'tampered pause marker rejects historical restore')
    oldkey=key.read_bytes();key.write_bytes(bytes([oldkey[0]^1])+oldkey[1:]);run(['scheduled-restore',bp,rh,dest],'RESTORE DROPBOX BACKUP',4);key.write_bytes(oldkey);check(P.renewals==renewal and not dest.exists(),'modified recovery key refused before credentials')
    blob=P.objects.pop(remote_name);run(['scheduled-restore',bp,rh,dest],'RESTORE DROPBOX BACKUP',4);P.objects[remote_name]=blob;check(not dest.exists() and P.uploads==uploads,'missing remote object produces no restoration or upload')
    P.corrupt=True;run(['scheduled-restore',bp,rh,dest],'RESTORE DROPBOX BACKUP',4);P.corrupt=False;check(not dest.exists() and P.uploads==uploads,'corrupt ciphertext publishes no plaintext')
    P.locked=True;run(['scheduled-restore',bp,rh,dest],'RESTORE DROPBOX BACKUP',4);P.locked=False;check(not dest.exists(),'locked credential store fails closed')
    shutil.rmtree(bsrc);run(['local-pause',bp],'PAUSE LOCAL BACKUP');run(['scheduled-restore',bp,rh,dest],'RESTORE DROPBOX BACKUP');check((dest/'version.txt').read_text()=='synthetic version 0' and not items[0][0].exists() and not bsrc.exists(),'direct historical restore succeeds with source and archive gone while schedule paused')
    check(P.uploads==uploads and not list(work.glob('.syspulse-tree-*')),'restore creates no remote copy and leaves no staging directory')
    # R133: portable recovery independent of original local records and account profile.
    ticket=work/'portable.ticket'; renewal=P.renewals; uploads=P.uploads
    run(['recovery-export',bp,rh,ticket],'NO',2);check(not ticket.exists() and P.renewals==renewal,'portable export requires explicit consent')
    run(['recovery-export',bp,'0'*64,ticket],'EXPORT DROPBOX RECOVERY',4);check(not ticket.exists(),'unknown snapshot cannot produce recovery ticket')
    run(['recovery-export',bp,rh,ticket],'EXPORT DROPBOX RECOVERY');raw=ticket.read_bytes();check(ticket.stat().st_mode & 0o777==0o600 and len(raw.splitlines())==5 and rh.encode() in raw and backlogprof.encode() not in raw and str(bsrc).encode() not in raw and key.read_bytes() not in raw and P.renewals==renewal,'private offline ticket contains no key, profile ID or source path')
    run(['recovery-export',bp,rh,ticket],'EXPORT DROPBOX RECOVERY',4);check(ticket.read_bytes()==raw,'existing recovery ticket is never overwritten')
    portable=work/'portable-restored';ticket.write_bytes(raw.replace(rh.encode(),b'0'*64));run(['recovery-restore',backlogprof,ticket,key,portable],'RESTORE DROPBOX RECOVERY',4);ticket.write_bytes(raw);check(not portable.exists() and P.renewals==renewal,'modified digest rejected by ticket MAC before network')
    otherkey=work/'other-portable.key';run(['key',otherkey],'CREATE KEY');run(['recovery-restore',backlogprof,ticket,otherkey,portable],'RESTORE DROPBOX RECOVERY',4);check(not portable.exists() and P.renewals==renewal,'wrong recovery key cannot authenticate ticket')
    ticket.chmod(0o644);run(['recovery-restore',backlogprof,ticket,key,portable],'RESTORE DROPBOX RECOVERY',4);ticket.chmod(0o600);check(not portable.exists() and P.renewals==renewal,'insecure ticket permissions rejected before network')
    run(['recovery-restore',backlogprof,ticket,key,portable],'NO',2);check(not portable.exists() and P.renewals==renewal,'portable recovery requires explicit consent')
    original_account=P.account;P.account='dbid:unrelated-portable-account';rc,out=enroll();assert rc==0;wrongprofile=re.search(r'Profile ID: ([a-f0-9]{32})',out)[1];P.account=original_account
    renewal=P.renewals;run(['recovery-restore',wrongprofile,ticket,key,portable],'RESTORE DROPBOX RECOVERY',4);check(not portable.exists() and P.renewals==renewal,'ticket rejects a different account before refresh')
    rc,out=enroll();assert rc==0;fresh=re.search(r'Profile ID: ([a-f0-9]{32})',out)[1];P.vault.pop(backlogprof)
    for old in profiles.glob('backlog*'): old.unlink()
    shutil.rmtree(bst);fetched.unlink();shutil.rmtree(work/'oldest-restored');shutil.rmtree(dest)
    blob=P.objects.pop(remote_name);run(['recovery-restore',fresh,ticket,key,portable],'RESTORE DROPBOX RECOVERY',4);P.objects[remote_name]=blob;check(not portable.exists() and P.uploads==uploads,'portable recovery missing object fails without uploads')
    P.corrupt=True;run(['recovery-restore',fresh,ticket,key,portable],'RESTORE DROPBOX RECOVERY',4);P.corrupt=False;check(not portable.exists() and P.uploads==uploads,'portable recovery corrupt object publishes no plaintext')
    run(['recovery-restore',fresh,ticket,key,portable],'RESTORE DROPBOX RECOVERY');check((portable/'version.txt').read_text()=='synthetic version 0' and not bp.exists() and backlogprof not in P.vault and not bst.exists(),'fresh OAuth profile restores after original profile, source and archive loss')
    run(['recovery-restore',fresh,ticket,key,portable],'RESTORE DROPBOX RECOVERY',4);check((portable/'version.txt').read_text()=='synthetic version 0' and P.uploads==uploads and not list(work.glob('.syspulse-tree-*')),'portable recovery never overwrites or uploads; staging cleaned')
    # R135: compare authenticated serialized tree, not mtime/size or ciphertext randomness.
    P.quota=10**9;rc,out=enroll();assert rc==0;dedup_profile=re.search(r'Profile ID: ([a-f0-9]{32})',out)[1]
    dd=work/'dedup-source';dd.mkdir(mode=0o700);ds=work/'dedup-store';ds.mkdir(mode=0o700);dp=profiles/'dedup'
    f=dd/'data';f.write_bytes(b'first content');(dd/'empty').mkdir();run(['local-create',dp,dd,key,ds,1],'ENABLE LOCAL BACKUP')
    out=run(['scheduled-enroll',dp,dedup_profile],'ENABLE DROPBOX SCHEDULE');dpins=re.search(r'Profile SHA256: ([a-f0-9]{64}) Grant SHA256: ([a-f0-9]{64})',out).groups();dargs=['scheduled-run',dp,*dpins]
    uploads=P.uploads;run(dargs,'');original=next(ds.glob('*.spc'));oldhash=hashlib.sha256(original.read_bytes()).hexdigest()
    check(P.uploads==uploads+1 and len(list(ds.glob('*.spc')))==1,'R135 initial scheduled snapshot uploaded')
    def age_all():
        for j,r in enumerate(sorted(profiles.glob('dedup.receipt-*'),key=lambda x:int(x.read_text().splitlines()[1]))):
            lines=r.read_text().splitlines();lines[1]=str(int(time.time())-10800+j);r.write_text('\n'.join(lines)+'\n')
    age_all();renewals=P.renewals;P.quota=0;out=run(dargs,'')
    check('Unchanged directory content' in out and P.uploads==uploads+1 and P.renewals==renewals,'R135 unchanged due snapshot needs no new cloud quota or OAuth refresh')
    check(len(list(ds.glob('*.spc')))==1 and len(list(profiles.glob('dedup.receipt-*')))==1 and not (profiles/'dedup.pending').exists(),'R135 unchanged due check creates no archive, receipt or lingering transaction')
    os.utime(f,None);out=run(dargs,'');check('Unchanged directory content' in out and hashlib.sha256(original.read_bytes()).hexdigest()==oldhash,'R135 timestamp-only change keeps identical authenticated content')
    old=f.stat();f.write_bytes(b'other content');os.utime(f,ns=(old.st_atime_ns,old.st_mtime_ns));P.quota=10**9;run(dargs,'')
    check(P.uploads==uploads+2 and len(list(ds.glob('*.spc')))==2,'R135 same-length same-mtime content modification creates independent snapshot')
    age_all();f.rename(dd/'renamed');run(dargs,'');check(P.uploads==uploads+3,'R135 rename detected as content-tree change')
    age_all();(dd/'empty').rmdir();run(dargs,'');check(P.uploads==uploads+4,'R135 empty-directory deletion creates new snapshot')
    latest=max(profiles.glob('dedup.receipt-*'),key=lambda x:int(x.read_text().splitlines()[1]));latest_archive=ds/latest.read_text().splitlines()[2];latest_hash=latest.read_text().splitlines()[3];raw=latest_archive.read_bytes();latest_archive.write_bytes(raw+b'bad');renewals=P.renewals;run(dargs,'',4);latest_archive.write_bytes(raw)
    check(P.renewals==renewals and P.uploads==uploads+4,'R135 damaged previous archive cannot authorize reuse')
    shutil.rmtree(dd);original.unlink();dest=work/'dedup-original';run(['scheduled-restore',dp,oldhash,dest],'RESTORE DROPBOX BACKUP');check((dest/'data').read_bytes()==b'first content' and (dest/'empty').is_dir(),'R135 original snapshot remains independently recoverable')
    dest=work/'dedup-latest';run(['scheduled-restore',dp,latest_hash,dest],'RESTORE DROPBOX BACKUP');check((dest/'renamed').read_bytes()==b'other content' and not (dest/'empty').exists(),'R135 changed snapshot restores without dependency chain')
    # R136: distant duplicate raw and compressed chunks across files, with independent cloud restore.
    P.quota=10**9;rc,out=enroll();assert rc==0;global_profile=re.search(r'Profile ID: ([a-f0-9]{32})',out)[1]
    gd=work/'global-source';gd.mkdir(mode=0o700); chunk=65536
    # Exactly reproducible incompressible fixture: 66 distinct blocks, above legacy 64-window.
    import random
    rng=random.Random(136);blocks=[rng.randbytes(chunk) for _ in range(66)]
    unique=b''.join(blocks);repeated=unique*4;compressed=b'Z'*chunk
    (gd/'a').write_bytes(compressed+unique);(gd/'b').write_bytes(repeated+compressed);(gd/'c').write_bytes(blocks[0][:123]);(gd/'d').write_bytes(blocks[0][:123])
    arc=work/'global.spc';out=run(['seal',gd,key,arc],'SEAL TREE');logical=2*chunk+len(unique)+len(repeated)+246
    check(str(logical)+' logical bytes' in out,'R136 whole-snapshot dedup preserves logical byte accounting')
    check(arc.stat().st_size<len(unique)+20000,'R136 distant raw and compressed duplicates occupy approximately one unique copy')
    check(arc.stat().st_size<logical//4,'R136 distant duplicate fixture saves more than 75 percent versus logical size')
    hd=hashlib.sha256(arc.read_bytes()).hexdigest();name='/sp-'+hd+'.spc';uploads=P.uploads;run(['upload',global_profile,arc,key],'UPLOAD DROPBOX')
    check(P.uploads==uploads+1 and hashlib.sha256(P.objects[name]).hexdigest()==hd,'R136 extended archive authenticated by independent cloud readback')
    P.quota=0;run(['upload',global_profile,arc,key],'UPLOAD DROPBOX');check(P.uploads==uploads+1,'R136 duplicate upload at full quota preserves extended archive')
    shutil.rmtree(gd);arc.unlink();fetched=work/'global-fetched.spc';run(['fetch',global_profile,fetched,key,hd],'FETCH DROPBOX')
    check(hashlib.sha256(fetched.read_bytes()).hexdigest()==hd,'R136 fresh download without local source or archive matches digest')
    dst=work/'global-restored';run(['restore',fetched,wrong,dst],'RESTORE TREE',4);check(not dst.exists(),'R136 wrong key refuses extended snapshot publication')
    run(['restore',fetched,key,dst],'RESTORE TREE');check((dst/'a').read_bytes()==compressed+unique and (dst/'b').read_bytes()==repeated+compressed,'R136 distant raw and compressed chunk references restore exactly')
    check((dst/'c').read_bytes()==blocks[0][:123] and (dst/'d').read_bytes()==blocks[0][:123],'R136 short chunks and cross-file duplicates restore exactly')
    run(['restore',fetched,key,dst],'RESTORE TREE',4);check((dst/'b').read_bytes()==repeated+compressed and not list(work.glob('.syspulse-tree-*')),'R136 extended snapshot cannot overwrite destination and leaves no failed staging tree')
    # Extended-format scheduling and portable disaster recovery.
    P.quota=10**9;gs=work/'global-store';gs.mkdir(mode=0o700);gp=profiles/'global-dedup'
    run(['local-create',gp,dst,key,gs,1],'ENABLE LOCAL BACKUP');out=run(['scheduled-enroll',gp,global_profile],'ENABLE DROPBOX SCHEDULE')
    pins=re.search(r'Profile SHA256: ([a-f0-9]{64}) Grant SHA256: ([a-f0-9]{64})',out).groups();args=['scheduled-run',gp,*pins]
    uploads=P.uploads;run(args,'');rec=next(profiles.glob('global-dedup.receipt-*'));lines=rec.read_text().splitlines();oldhash=lines[3];arc=gs/lines[2]
    check(P.uploads==uploads+1 and arc.stat().st_size<len(unique)+20000,'R136 recurring backup uses extended-format deduplication')
    lines[1]=str(int(time.time())-10800);rec.write_text('\n'.join(lines)+'\n');renewals=P.renewals;P.quota=0;out=run(args,'')
    check('Unchanged directory content' in out and P.uploads==uploads+1 and P.renewals==renewals,'R136 extended-format unchanged due backup skips redundant upload and refresh')
    ticket=work/'global-ticket';run(['recovery-export',gp,oldhash,ticket],'EXPORT DROPBOX RECOVERY');check(ticket.exists(),'R136 portable authenticated ticket exported for extended-format archive')
    shutil.rmtree(dst);arc.unlink();newdest=work/'global-ticket-restored';run(['recovery-restore',global_profile,ticket,key,newdest],'RESTORE DROPBOX RECOVERY')
    check((newdest/'a').read_bytes()==compressed+unique and (newdest/'b').read_bytes()==repeated+compressed,'R136 portable recovery independently restores extended-format archive')
    check(P.uploads==uploads+1 and (newdest/'c').read_bytes()==blocks[0][:123],'R136 portable recovery creates no remote object and preserves short chunks')
    # R137 manual two-object delta: exact remote base must already exist.
    P.quota=10**9;ds=work/'delta-source';ds.mkdir(mode=0o700);payload=random.Random(137).randbytes(4*1024*1024);(ds/'blob').write_bytes(payload)
    db=work/'delta-base.spc';dt=work/'delta-target.spc';dd=work/'delta.spc';run(['seal',ds,key,db],'SEAL TREE');changed=payload[:1048576]+b'R137'+payload[1048580:];(ds/'blob').write_bytes(changed);run(['seal',ds,key,dt],'SEAL TREE');run(['delta-create',db,dt,key,dd],'CREATE DELTA')
    bh=hashlib.sha256(db.read_bytes()).hexdigest();dh=hashlib.sha256(dd.read_bytes()).hexdigest();bn='/sp-'+bh+'.spc';dn='/sp-'+dh+'.spc';up=P.uploads
    check(dd.stat().st_size<dt.stat().st_size//10,'R137 changed snapshot delta reuses distant full-base blocks')
    out=run(['delta-upload',global_profile,db,dd,key],'UPLOAD DROPBOX DELTA',4);check('DELTA_BASE_REFUSED' in out and P.uploads==up and dn not in P.objects,'R137 absent remote base refuses delta publication')
    run(['upload',global_profile,db,key],'UPLOAD DROPBOX');check(P.uploads==up+1 and bn in P.objects,'R137 full base uploaded and authenticated independently')
    run(['upload',global_profile,dd,key],'UPLOAD DROPBOX',4);check(P.uploads==up+1,'R137 normal full snapshot route refuses dependent delta')
    out=run(['delta-upload',global_profile,db,dd,key],'UPLOAD DROPBOX DELTA');check('DELTA_BASE_OK' in out and P.uploads==up+2 and P.objects[dn]==dd.read_bytes(),'R137 exact base and delta independently read back from provider')
    P.quota=0;run(['delta-upload',global_profile,db,dd,key],'UPLOAD DROPBOX DELTA');check(P.uploads==up+2,'R137 repeat delta upload consumes no extra quota')
    wrongBase=work/'wrong-delta-base.spc';run(['seal',ds,key,wrongBase],'SEAL TREE');run(['delta-upload',global_profile,wrongBase,dd,key],'UPLOAD DROPBOX DELTA',4);check(P.uploads==up+2,'R137 wrong local base refused before upload')
    shutil.rmtree(ds);dt.unlink();db.unlink();dd.unlink();newbase=work/'delta-base-fetched.spc';newdelta=work/'delta-fetched.spc';run(['fetch',global_profile,newbase,key,bh],'FETCH DROPBOX')
    originalbase=P.objects.pop(bn);run(['delta-fetch',global_profile,newbase,newdelta,key,dh],'FETCH DROPBOX DELTA',4);check(not newdelta.exists(),'R137 missing remote base refuses delta download publication');P.objects[bn]=originalbase
    run(['delta-fetch',global_profile,newbase,newdelta,key,dh],'FETCH DROPBOX DELTA');check(hashlib.sha256(newdelta.read_bytes()).hexdigest()==dh,'R137 fresh delta download matches pinned ciphertext')
    output=work/'delta-restored';run(['delta-restore',newbase,newdelta,key,output],'RESTORE DELTA');check((output/'blob').read_bytes()==changed,'R137 complete independent remote two-object recovery after local loss')
    # R139 automated incremental schedule: full base plus one-layer delta, persistent retry and portable recovery.
    P.quota=10**9;rc,out=enroll();assert rc==0;incprof=re.search(r'Profile ID: ([a-f0-9]{32})',out)[1]
    incsrc=work/'incremental-source';incsrc.mkdir(mode=0o700);incstore=work/'incremental-store';incstore.mkdir(mode=0o700);incp=profiles/'incremental';data=random.Random(139).randbytes(4*1024*1024);(incsrc/'blob').write_bytes(data)
    run(['local-create',incp,incsrc,key,incstore,1],'ENABLE LOCAL BACKUP');out=run(['scheduled-enroll',incp,incprof],'ENABLE DROPBOX SCHEDULE');pins=re.search(r'Profile SHA256: ([a-f0-9]{64}) Grant SHA256: ([a-f0-9]{64})',out).groups();iargs=['scheduled-run',incp,*pins]
    count=P.uploads;run(iargs,'');base_receipt=next(profiles.glob('incremental.receipt-*'));base_lines=base_receipt.read_text().splitlines();base_hash=base_lines[3];base_name='/sp-'+base_hash+'.spc';check(P.uploads==count+1 and base_name in P.objects,'R139 initial full checkpoint remains independently recoverable')
    base_lines[1]=str(int(time.time())-10800);base_receipt.write_text('\n'.join(base_lines)+'\n');changed=data[:1048576]+b'R139'+data[1048580:];(incsrc/'blob').write_bytes(changed)
    # Remove the remote base temporarily; no orphan delta may be uploaded.
    base_bytes=P.objects.pop(base_name);run(iargs,'',4);check(P.uploads==count+1 and len(list(profiles.glob('incremental.dropbox-receipt-*')))==1,'R139 missing remote base blocks dependent upload');P.objects[base_name]=base_bytes
    candidate=next(incstore.glob('.spdelta-*'));candidate_bytes=candidate.read_bytes();delta_hash=hashlib.sha256(candidate_bytes).hexdigest();delta_name='/sp-'+delta_hash+'.spc';check(len(candidate_bytes)<len(base_bytes)//10,'R139 automatic changed-chunk delta saves over 90 percent upload bytes')
    P.interrupt=True;run(iargs,'',4);P.interrupt=False;check(P.uploads==count+2 and P.objects[delta_name]==candidate_bytes and len(list(profiles.glob('incremental.dropbox-receipt-*')))==1,'R139 ambiguous delta upload retains candidate and no success receipt')
    P.quota=0;out=run(iargs,'');check('incremental upload' in out and P.uploads==count+2 and candidate.read_bytes()==candidate_bytes,'R139 exact-ciphertext retry succeeds at full quota without duplicate upload')
    newer=max(profiles.glob('incremental.receipt-*'),key=lambda x:int(x.read_text().splitlines()[1]));selected=newer.read_text().splitlines()[3];renewals=P.renewals;out=run(['scheduled-status',incp],'');check(f'INCREMENTAL {selected} {base_hash} {delta_hash}' in out and P.renewals==renewals,'R139 inventory maps stable snapshot identity to exact full base and delta without network')
    rec=next(r for r in profiles.glob('incremental.dropbox-receipt-*') if r.read_text().startswith('SPDROPBOXDELTA2'));raw=rec.read_bytes();rec.write_bytes(raw.replace(delta_hash.encode(),b'f'*64));run(['scheduled-verify',incp,selected],'VERIFY DROPBOX BACKUP',4);rec.write_bytes(raw);check(P.renewals==renewals,'R139 altered delta receipt HMAC rejected before credentials')
    iticket=work/'incremental-ticket';run(['recovery-export',incp,selected,iticket],'EXPORT DROPBOX RECOVERY');check(iticket.read_bytes().startswith(b'SPDROPBOXRECOVERY2') and base_hash.encode() in iticket.read_bytes() and delta_hash.encode() in iticket.read_bytes(),'R139 portable ticket authenticates both remote object identifiers')
    shutil.rmtree(incsrc);shutil.rmtree(incstore);run(['scheduled-verify',incp,selected],'VERIFY DROPBOX BACKUP');dest=work/'incremental-restored';run(['scheduled-restore',incp,selected,dest],'RESTORE DROPBOX BACKUP');check((dest/'blob').read_bytes()==changed,'R139 scheduled restore succeeds after complete local source and archive loss')
    base_bytes=P.objects.pop(base_name);run(['recovery-restore',incprof,iticket,key,work/'incremental-missing'],'RESTORE DROPBOX RECOVERY',4);P.objects[base_name]=base_bytes;check(not (work/'incremental-missing').exists(),'R139 portable recovery with missing base publishes no plaintext')
    for x in profiles.glob('incremental*'): x.unlink()
    rc,out=enroll();assert rc==0;fresh=re.search(r'Profile ID: ([a-f0-9]{32})',out)[1];P.vault.pop(incprof);dest=work/'incremental-portable';run(['recovery-restore',fresh,iticket,key,dest],'RESTORE DROPBOX RECOVERY');check((dest/'blob').read_bytes()==changed and not incp.exists(),'R139 fresh-profile portable recovery restores the exact delta after schedule loss')
    # Bounded checkpoint interval and full fallback: no dependency chains.
    P.quota=10**9;periodsrc=work/'period-source';periodsrc.mkdir(mode=0o700);periodstore=work/'period-store';periodstore.mkdir(mode=0o700);periodp=profiles/'period';perioddata=bytearray(random.Random(140).randbytes(1024*1024+65536));(periodsrc/'blob').write_bytes(perioddata)
    run(['local-create',periodp,periodsrc,key,periodstore,1],'ENABLE LOCAL BACKUP');out=run(['scheduled-enroll',periodp,fresh],'ENABLE DROPBOX SCHEDULE');ppins=re.search(r'Profile SHA256: ([a-f0-9]{64}) Grant SHA256: ([a-f0-9]{64})',out).groups();pargs=['scheduled-run',periodp,*ppins];run(pargs,'')
    def period_age():
        for j,r in enumerate(sorted(profiles.glob('period.receipt-*'),key=lambda x:int(x.read_text().splitlines()[1]))):
            lines=r.read_text().splitlines();lines[1]=str(int(time.time())-10800+j);r.write_text('\n'.join(lines)+'\n')
    period_base=next(profiles.glob('period.receipt-*')).read_text().splitlines()[3]
    for j in range(7):
        period_age();perioddata[65536+j]^=1;(periodsrc/'blob').write_bytes(perioddata);out=run(pargs,'');check('incremental upload' in out,'R139 bounded delta checkpoint '+str(j+1))
    period_age();perioddata[65544]^=1;(periodsrc/'blob').write_bytes(perioddata);out=run(pargs,'');current=max(profiles.glob('period.receipt-*'),key=lambda x:int(x.read_text().splitlines()[1])).read_text().splitlines()[3];check('incremental upload' not in out and '/sp-'+current+'.spc' in P.objects,'R139 periodic full checkpoint after seven deltas')
    delta_receipts=[x.read_text().splitlines() for x in profiles.glob('period.dropbox-receipt-*') if x.read_text().startswith('SPDROPBOXDELTA2')];check(len(delta_receipts)==7 and all(x[5]==period_base for x in delta_receipts),'R139 all seven deltas reference the same full base, not a chain')
    period_age();(periodsrc/'blob').write_bytes(random.Random(141).randbytes(len(perioddata)));out=run(pargs,'');current=max(profiles.glob('period.receipt-*'),key=lambda x:int(x.read_text().splitlines()[1])).read_text().splitlines()[3];check('incremental upload' not in out and '/sp-'+current+'.spc' in P.objects,'R139 dense changed data falls back to independently recoverable full snapshot')
    legstore=work/'legacy-store';legstore.mkdir(mode=0o700);legp=profiles/'legacy';run(['local-create',legp,periodsrc,key,legstore,1],'ENABLE LOCAL BACKUP');out=run(['scheduled-enroll',legp,fresh],'ENABLE DROPBOX SCHEDULE');legpins=re.search(r'Profile SHA256: ([a-f0-9]{64}) Grant SHA256: ([a-f0-9]{64})',out).groups();legacy=profiles/'legacy.dropbox';legacy.write_text(legacy.read_text().replace('SPDROPGRANT2','SPDROPGRANT1',1));legacy_pin=hashlib.sha256(legacy.read_bytes()).hexdigest();run(['scheduled-run',legp,legpins[0],legacy_pin],'');check(next(profiles.glob('legacy.dropbox-receipt-*')).read_text().startswith('SPDROPBOXRECEIPT1'),'R139 legacy full-only grant is still parsed and executed')
    P.bad_store=True;rc,out=enroll();P.bad_store=False;check(rc==4 and 'KEYRING_SAVE_REFUSED' in out,'R139 corrupted credential store readback prevents enrollment success')
    P.bad_store=True;run(['recovery-restore',fresh,iticket,key,work/'bad-rotation'],'RESTORE DROPBOX RECOVERY',4);P.bad_store=False;check(not (work/'bad-rotation').exists(),'R139 corrupted rotated credential cannot authorize a restoration')
    if '--large' in sys.argv:
        # Exercise the actual production multipart threshold, not a test-only lowered limit.
        P.quota=10**9;P.scope=None;rc,out=enroll();assert rc==0;largeprof=re.search(r'Profile ID: ([a-f0-9]{32})',out)[1]
        large=work/'large-source';large.mkdir(mode=0o700);blob=large/'large-random.bin';h=hashlib.sha256()
        with blob.open('wb') as f:
            for _ in range(145):
                b=os.urandom(1024*1024);h.update(b);f.write(b)
        largedigest=h.hexdigest();big=work/'big.spc';run(['seal',large,key,big],'SEAL TREE');check(big.stat().st_size>150000000,'actual 145 MiB incompressible directory exceeds old tree and single-request limits')
        def filehash(p):
            d=hashlib.sha256()
            with p.open('rb') as f:
                for b in iter(lambda:f.read(1024*1024),b''):d.update(b)
            return d.hexdigest()
        big_hash=filehash(big); big_name='/sp-'+big_hash+'.spc';uploads=P.uploads
        P.deny_append=True;out=run(['upload',largeprof,big,key],'UPLOAD DROPBOX',4);P.deny_append=False;check('SESSION_APPEND_REFUSED' in out and big_name not in P.objects and P.uploads==uploads,'interrupted multipart append publishes no object')
        P.interrupt_finish=True;out=run(['upload',largeprof,big,key],'UPLOAD DROPBOX',4);P.interrupt_finish=False;check('SESSION_FINISH_UNCONFIRMED' in out and P.uploads==uploads+1 and P.session_finishes==1 and P.session_appends>0,'multipart finish committed once despite lost response')
        P.quota=0;run(['upload',largeprof,big,key],'UPLOAD DROPBOX');check(P.uploads==uploads+1 and P.session_starts==2,'retry at full quota independently authenticates committed multipart object without a new session')
        shutil.rmtree(large);big.unlink();remote=work/'big-fetched.spc';run(['fetch',largeprof,remote,key,big_hash],'FETCH DROPBOX');check(filehash(remote)==big_hash,'large remote ciphertext matches pinned digest after local removal')
        dest=work/'big-restored';run(['restore',remote,key,dest],'RESTORE TREE');check((dest/'large-random.bin').stat().st_size==145*1024*1024 and filehash(dest/'large-random.bin')==largedigest,'large independent directory restoration exactly matches original hash')
    if '--capacity' in sys.argv:
        # Real logical 1 GiB at production limits, sparse synthetic data; no large RAM buffer.
        limit=1024**3; capacity=work/'capacity-source';capacity.mkdir(mode=0o700)
        giant=capacity/'large.bin';marker=b'R134-synthetic-nonzero-marker'
        with giant.open('wb') as f:
            f.write(marker);f.seek(limit//2);f.write(marker);f.truncate(limit)
        (capacity/'empty').touch(); oversized=work/'oversized';os.truncate(giant,limit+1)
        run(['seal',capacity,key,oversized],'SEAL TREE',4);check(not oversized.exists(),'R134 rejects logical 1 GiB plus one byte before publication')
        os.truncate(giant,limit);extra=capacity/'a-extra';extra.write_bytes(b'x')
        run(['seal',capacity,key,oversized],'SEAL TREE',4);check(not oversized.exists(),'R134 aggregate directory limit cannot be bypassed across files');extra.unlink()
        def streamhash(path):
            h=hashlib.sha256()
            with path.open('rb') as f:
                for b in iter(lambda:f.read(1024*1024),b''):h.update(b)
            return h.hexdigest()
        expected=streamhash(giant);arc=work/'capacity.spc';out=run(['seal',capacity,key,arc],'SEAL TREE')
        check(str(limit)+' logical bytes' in out and arc.stat().st_size<1024**2,'R134 exact 1 GiB directory accepted and deduplicated without changing archive format')
        P.quota=10**9;rc,out=enroll();assert rc==0;cp=re.search(r'Profile ID: ([a-f0-9]{32})',out)[1]
        hd=streamhash(arc);name='/sp-'+hd+'.spc';uploads=P.uploads;run(['upload',cp,arc,key],'UPLOAD DROPBOX')
        check(P.uploads==uploads+1 and hashlib.sha256(P.objects[name]).hexdigest()==hd,'R134 exact-capacity logical snapshot independently verified in virtual cloud')
        P.quota=0;run(['upload',cp,arc,key],'UPLOAD DROPBOX');check(P.uploads==uploads+1,'R134 capacity snapshot duplicate does not consume additional quota')
        shutil.rmtree(capacity);arc.unlink();fetched=work/'capacity-fetched.spc';run(['fetch',cp,fetched,key,hd],'FETCH DROPBOX');check(streamhash(fetched)==hd,'R134 fresh-process download exact digest after local removal')
        dst=work/'capacity-restored';run(['restore',fetched,wrong,dst],'RESTORE TREE',4);check(not dst.exists(),'R134 wrong key cannot publish large plaintext')
        run(['restore',fetched,key,dst],'RESTORE TREE');restored=dst/'large.bin'
        check(restored.stat().st_size==limit and streamhash(restored)==expected,'R134 exact 1 GiB sparse directory restored byte-for-byte including trailing zero range')
        check((dst/'empty').stat().st_size==0 and restored.stat().st_mode&0o777==0o600,'R134 empty entry and private file permissions preserved')
        check(restored.stat().st_blocks*512<1024**2,'R134 sparse restore uses less than 1 MiB allocated disk for zero ranges on fixture filesystem')
        run(['restore',fetched,key,dst],'RESTORE TREE',4);check(streamhash(restored)==expected,'R134 large restoration refuses overwrite without changing existing data')
server.shutdown();server.server_close();print(f'{checks}/{checks} virtual OAuth / HTTP / encrypted restore checks passed; no real Dropbox or OS keyring involved.')
