// SPDX-License-Identifier: GPL-3.0-or-later
// Direct Dropbox scheduler: immutable grant, explicit consent, no shell or root.
namespace {
struct DropboxGrant {std::string profile,id,account,nonce;};
std::string dropboxGrantText(const DropboxGrant& g){return "SPDROPGRANT1\n"+g.profile+"\n"+g.id+"\n"+g.account+"\n"+g.nonce+"\n";}
std::string dropboxGrantHash(const DropboxGrant& g){auto text=dropboxGrantText(g);Hash h{};unsigned n=0;if(EVP_Digest(text.data(),text.size(),h.data(),&n,EVP_sha256(),nullptr)!=1||n!=h.size())return {};return hex(h.data(),h.size());}
bool readDropboxGrant(const Parent& pp,const std::string& hash,DropboxGrant& g){Parent gp{Fd(dup(pp.dir.n)),pp.leaf+".dropbox"};struct stat st{};auto fd=input(gp,st,16384);if(fd.n<0||(st.st_mode&0777)!=0600)return false;auto text=boundedText(fd.n,st.st_size);std::istringstream stream(text);std::string magic;return std::getline(stream,magic)&&magic=="SPDROPGRANT1"&&std::getline(stream,g.profile)&&g.profile==hash&&std::getline(stream,g.id)&&profileId(g.id)&&std::getline(stream,g.account)&&g.account.size()==43&&atom(g.account)&&std::getline(stream,g.nonce)&&profileId(g.nonce)&&text==dropboxGrantText(g)&&stable(fd.n,gp,st);}
bool accountPreflight(const std::string& id,std::string& pin,std::ostream& out,const std::function<bool()>& stop){auto lock=lockOAuth(id);OAuthAccount a;a.id=id;a.report=&out;if(lock.n<0||!loadOAuth(a)||!refreshOAuth(a,stop))return false;pin=challenge(a.client+"\n"+a.account);return pin.size()==43&&quotaOAuth(a,0,stop);}
Parent dropboxReceiptFor(const Parent& pp,const LocalReceipt& r,const std::string& grant){return Parent{Fd(dup(pp.dir.n)),pp.leaf+".dropbox-receipt-"+r.object.substr(3,32)+"-"+grant.substr(0,32)};}
std::string dropboxReceiptEvidence(const std::string& hash,const std::string& grant,const LocalReceipt& r){return "SPDROPBOXRECEIPT1\n"+hash+"\n"+grant+"\n"+r.object+"\n"+r.hash+"\n";}
// 0 = pending; 1 = exact historical evidence; -1 = damaged or inaccessible.
int dropboxReceiptState(const Parent& pp,const std::string& hash,const std::string& grant,const LocalReceipt& r){auto receipt=dropboxReceiptFor(pp,r,grant);if(receipt.dir.n<0)return -1;if(absent(receipt))return 0;struct stat st{};auto fd=input(receipt,st,16384);return fd.n>=0&&(st.st_mode&0777)==0600&&boundedText(fd.n,st.st_size)==dropboxReceiptEvidence(hash,grant,r)&&stable(fd.n,receipt,st)?1:-1;}

}
int enrollDropboxSchedule(const std::string& path,const std::string& id,std::istream& in,std::ostream& out,const std::function<bool()>& stop){
    std::unique_ptr<Parent> pp;Fd lock;struct stat st{};LocalProfile p;std::string hash;
    if(!openProfile(path,pp,lock,st,p,hash)||!profileId(id)||!profileIdentity(p,*pp,false)||pauseState(*pp,hash)<0)return 4;
    Parent gp{Fd(dup(pp->dir.n)),pp->leaf+".dropbox"};Parent legacy{Fd(dup(pp->dir.n)),pp->leaf+".cloud"};if(!absent(gp)||!absent(legacy))return 4;
    out<<"Authorize recurring Dropbox encrypted uploads for the selected local profile. Type ENABLE DROPBOX SCHEDULE\n"<<std::flush;std::string answer;if(!std::getline(in,answer)||answer!="ENABLE DROPBOX SCHEDULE")return 2;
    DropboxGrant g{hash,id,{},randomHex(16)};if(!profileId(g.nonce)||!accountPreflight(id,g.account,out,stop)||!stable(lock.n,*pp,st)||!profileIdentity(p,*pp,false)||!newText(gp,dropboxGrantText(g)))return 4;
    out<<"Dropbox recurring grant created. No timer installed. Profile SHA256: "<<hash<<" Grant SHA256: "<<dropboxGrantHash(g)<<"\n";return 0;
}
int revokeDropboxSchedule(const std::string& path,std::istream& in,std::ostream& out){std::unique_ptr<Parent> pp;Fd lock;struct stat st{};LocalProfile p;std::string hash;DropboxGrant g;if(!openProfile(path,pp,lock,st,p,hash)||!readDropboxGrant(*pp,hash,g))return 4;out<<"Revoke scheduled Dropbox uploads only; retain backups and credentials. Type REVOKE DROPBOX SCHEDULE\n"<<std::flush;std::string answer;if(!std::getline(in,answer)||answer!="REVOKE DROPBOX SCHEDULE")return 2;DropboxGrant current;if(!stable(lock.n,*pp,st)||!readDropboxGrant(*pp,hash,current)||dropboxGrantText(current)!=dropboxGrantText(g)||unlinkat(pp->dir.n,(pp->leaf+".dropbox").c_str(),0)||fsync(pp->dir.n))return 4;out<<"Scheduled grant revoked. Existing cloud objects retained.\n";return 0;}
int runDropboxSchedule(const std::string& path,std::ostream& out,const std::function<bool()>& stop,const std::string& profilePin,const std::string& grantPin){
    auto refuse=[&]{out<<"Scheduled Dropbox transfer incomplete. Local archives retained.\n";return 4;};
    if(!validHash(profilePin)||!validHash(grantPin))return refuse();
    // Reconcile every local receipt, not merely the newest. Limit new transfers per
    // invocation and defer creating a fresh snapshot while older work is pending.
    constexpr unsigned maxTransfers=4;
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::minutes(50);
    const std::function<bool()> bounded=[&]{return (stop&&stop())||std::chrono::steady_clock::now()>=deadline;};
    unsigned transferred=0;
    auto processBacklog=[&](bool& existed)->int{
        std::unique_ptr<Parent> pp;Fd lock;struct stat st{};LocalProfile p;std::string hash;DropboxGrant g;
        if(!openProfile(path,pp,lock,st,p,hash)||hash!=profilePin||!readDropboxGrant(*pp,hash,g)||dropboxGrantHash(g)!=grantPin)return 4;
        const auto paused=pauseState(*pp,hash);if(paused<0||bounded())return 4;if(paused){out<<"Paused: no cloud transfer.\n";return 2;}
        LocalReceipt latest;std::vector<LocalReceipt> all;
        if(!scanLocalReceipts(*pp,latest,bounded,&all))return 4;
        const auto now=std::time(nullptr);if(now<=0||latest.epoch>static_cast<std::uint64_t>(now))return 4;
        existed=latest.epoch!=0;
        std::sort(all.begin(),all.end(),[](const auto& a,const auto& b){return a.epoch<b.epoch;});
        auto receiptFor=[&](const LocalReceipt& r){return dropboxReceiptFor(*pp,r,grantPin);};
        auto evidenceFor=[&](const LocalReceipt& r){return dropboxReceiptEvidence(hash,grantPin,r);};
        std::vector<LocalReceipt> pending;
        // Inspect every historical receipt before transferring anything. A damaged
        // old receipt must not silently disappear from the recovery inventory.
        for(const auto& r:all){
            if(bounded())return 4;
            const auto state=dropboxReceiptState(*pp,hash,grantPin,r);
            if(state<0)return 4;
            if(!state)pending.push_back(r);
        }
        if(existed&&!verifiedLocalReceipt(p,latest,bounded))return 4;
        if(pending.empty()&&existed)out<<"Historical Dropbox receipts match; no duplicate upload.\n";
        // Validate the entire next bounded batch before making any network call.
        for(std::size_t i=0;i<std::min<std::size_t>(pending.size(),maxTransfers-transferred);++i){if(bounded()||!verifiedLocalReceipt(p,pending[i],bounded))return 4;}
        for(const auto& r:pending){
            if(transferred>=maxTransfers){out<<"Dropbox backlog deferred: bounded transfer batch exhausted.\n";return 3;}
            if(bounded()||!verifiedLocalReceipt(p,r,bounded))return 4;
            auto receipt=receiptFor(r);if(!absent(receipt))return 4;
            std::istringstream yes("UPLOAD DROPBOX\n");std::ostringstream hidden;
            if(transferDropboxPinned(true,g.id,p.workspace+"/"+r.object,p.key,r.hash,yes,hidden,bounded,g.account,p.keyHash)!=0)return 4;
            DropboxGrant current;if(!stable(lock.n,*pp,st)||!readDropboxGrant(*pp,hash,current)||dropboxGrantText(current)!=dropboxGrantText(g)||!verifiedLocalReceipt(p,r,bounded)||!newText(receipt,evidenceFor(r)))return 4;
            ++transferred;out<<"Scheduled Dropbox upload and independent authenticated readback recorded.\n";
        }
        return 0;
    };
    bool existed=false;int first=processBacklog(existed);if(first==2)return 0;if(first)return refuse();
    if(runCloudLocalProfile(path,out,bounded,profilePin)!=0)return refuse();
    const int next=processBacklog(existed);if(next==2)return 0;if(next||!existed)return refuse();return 0;
}
int exportDropboxScheduleTimer(const std::string& path,const std::string& dest,std::istream& in,std::ostream& out){
    std::unique_ptr<Parent> pp;Fd lock;struct stat st{};LocalProfile p;std::string hash;DropboxGrant g;auto target=parent(dest);
    if(!timerPath(path)||!timerPath(dest)||!target||!privateDir(target->dir.n)||!absent(*target)||!openProfile(path,pp,lock,st,p,hash)||!profileIdentity(p,*pp,false)||pauseState(*pp,hash)<0||!readDropboxGrant(*pp,hash,g))return 4;
    auto source=parent(p.source);struct stat ss{};if(!source||fstatat(source->dir.n,source->leaf.c_str(),&ss,AT_SYMLINK_NOFOLLOW)||ancestor(target->dir.n,ss))return 4;
    auto grant=dropboxGrantHash(g);Hash h{};unsigned n=0;if(!validHash(grant)||EVP_Digest(path.data(),path.size(),h.data(),&n,EVP_sha256(),nullptr)!=1||n!=h.size())return 4;auto name="syspulse-dropbox-"+hex(h.data(),16);
    out<<"Export pinned ordinary-user Dropbox timer. No activation. Type EXPORT DROPBOX TIMER\n"<<std::flush;std::string answer;if(!std::getline(in,answer)||answer!="EXPORT DROPBOX TIMER")return 2;
    DropboxGrant current;if(!readDropboxGrant(*pp,hash,current)||dropboxGrantHash(current)!=grant||!stable(lock.n,*pp,st)||!profileIdentity(p,*pp,false)||mkdirat(target->dir.n,target->leaf.c_str(),0700))return 4;
    Fd dir(openat(target->dir.n,target->leaf.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));if(dir.n<0||!privateDir(dir.n))return 4;
    Parent sp{Fd(dup(dir.n)),name+".service"},tp{Fd(dup(dir.n)),name+".timer"};
    const auto service="[Unit]\nDescription=SysPulse Dropbox backup due check\n[Service]\nType=oneshot\nExecStart=/usr/bin/syspulse-native-inspect --dropbox-scheduled-run \""+path+"\" "+hash+" "+grant+"\nUMask=0077\nNoNewPrivileges=yes\nNice=10\nTimeoutStartSec=60min\n";
    const auto timer="[Unit]\nDescription=SysPulse Dropbox backup timer\n[Timer]\nOnCalendar=hourly\nPersistent=true\nAccuracySec=1min\nUnit="+name+".service\n[Install]\nWantedBy=timers.target\n";
    if(!newText(sp,service)||!newText(tp,timer)||fsync(target->dir.n))return 4;
    out<<"Dropbox timer exported, not installed.\n";return 0;
}

// Read-only remote verification independent of the local source and ciphertext.
int inspectDropboxSchedule(const std::string& path,std::ostream& out,const std::function<bool()>& stop){
    auto refuse=[&]{out<<"Dropbox schedule inventory refused; no status certified.\n";return 4;};
    std::unique_ptr<Parent> pp;Fd lock;struct stat st{};LocalProfile p;std::string hash;DropboxGrant g;LocalReceipt latest;std::vector<LocalReceipt> all;
    if(!openProfile(path,pp,lock,st,p,hash)||!readDropboxGrant(*pp,hash,g)||!scanLocalReceipts(*pp,latest,stop,&all))return refuse();
    const auto grant=dropboxGrantHash(g);const auto paused=pauseState(*pp,hash);const auto now=std::time(nullptr);
    if(!validHash(grant)||paused<0||now<=0||latest.epoch>static_cast<std::uint64_t>(now))return refuse();
    std::sort(all.begin(),all.end(),[](const auto& a,const auto& b){return a.epoch<b.epoch;});
    std::ostringstream report;unsigned historical=0,pending=0;
    for(const auto& r:all){if(stop&&stop())return refuse();const auto state=dropboxReceiptState(*pp,hash,grant,r);if(state<0)return refuse();if(state)++historical;else ++pending;report<<"SNAPSHOT "<<r.epoch<<" "<<r.hash<<" "<<(state?"HISTORICAL_RECEIPT":"PENDING")<<"\n";}
    DropboxGrant current;if(!stable(lock.n,*pp,st)||!readDropboxGrant(*pp,hash,current)||dropboxGrantText(current)!=dropboxGrantText(g)||pauseState(*pp,hash)!=paused||(stop&&stop()))return refuse();
    out<<"Schedule: "<<(paused?"PAUSED":"ENABLED")<<"\nHistorical receipts: "<<historical<<" Pending: "<<pending<<"\n"<<report.str()<<"Offline receipt inventory only; current remote availability not verified. No credentials accessed.\n";return 0;
}
static int recoverDropboxSchedule(const std::string& path,std::istream& in,std::ostream& out,const std::function<bool()>& stop,const std::string& selected,const std::string& dest){
    const bool restoring=!dest.empty();
    auto target=restoring?parent(dest):nullptr;
    auto refuse=[&]{out<<"Current remote backup not verified; historical receipts are not proof of availability.\n";return 4;};
    std::unique_ptr<Parent> pp;Fd lock;struct stat st{};LocalProfile p;std::string hash;DropboxGrant g;LocalReceipt last;
    std::vector<LocalReceipt> all;
    if((restoring&&(!target||!privateDir(target->dir.n)||!absent(*target)||!validHash(selected)))||(!selected.empty()&&!validHash(selected))||!openProfile(path,pp,lock,st,p,hash)||!readDropboxGrant(*pp,hash,g)||!scanLocalReceipts(*pp,last,stop,&all)||!last.epoch)return refuse();
    const auto now=std::time(nullptr);if(now<=0||last.epoch>static_cast<std::uint64_t>(now))return refuse();
    const auto grant=dropboxGrantHash(g);if(!validHash(grant))return refuse();
    const auto paused=pauseState(*pp,hash);if(paused<0)return refuse();
    unsigned matches=0;for(const auto& r:all){if(stop&&stop())return refuse();const int state=dropboxReceiptState(*pp,hash,grant,r);if(state<0)return refuse();if(!selected.empty()&&r.hash==selected&&state==1){last=r;++matches;}}if(!selected.empty()&&matches!=1)return refuse();
    auto receipt=dropboxReceiptFor(*pp,last,grant);
    const auto evidence=dropboxReceiptEvidence(hash,grant,last);
    struct stat rs{},ks{};auto rf=input(receipt,rs,16384);auto kp=parent(p.key);
    if(rf.n<0||(rs.st_mode&0777)!=0600||boundedText(rf.n,rs.st_size)!=evidence||!stable(rf.n,receipt,rs)||!kp||!privateDir(kp->dir.n))return refuse();
    auto kf=input(*kp,ks,32);Key key;if(kf.n<0||ks.st_size!=32||(ks.st_mode&0777)!=0600||digestFile(kf.n,32)!=p.keyHash||lseek(kf.n,0,SEEK_SET)<0||!readAll(kf.n,key.bytes.data(),32)||!stable(kf.n,*kp,ks))return refuse();
    out<<(restoring?"Download and restore selected Dropbox snapshot into a NEW private directory. No upload or deletion. Type RESTORE DROPBOX BACKUP\n":"Download and authenticate the selected receipted Dropbox snapshot. No upload, deletion or local archive publication. Type VERIFY DROPBOX BACKUP\n")<<std::flush;
    std::string answer;if(!std::getline(in,answer)||answer!=(restoring?"RESTORE DROPBOX BACKUP":"VERIFY DROPBOX BACKUP")||(stop&&stop()))return 2;
    auto accountLock=lockOAuth(g.id);OAuthAccount a;a.id=g.id;a.report=&out;
    if(accountLock.n<0||!loadOAuth(a)||challenge(a.client+"\n"+a.account)!=g.account||!refreshOAuth(a,stop))return refuse();
    Fd stage(openat(pp->dir.n,".",O_TMPFILE|O_RDWR|O_CLOEXEC,0600));if(stage.n<0)return refuse();Response response;response.fd=stage.n;response.limit=dropboxCap;
    if(!getObject(a,last.hash,response,stop))return refuse();
    out<<"OAUTH_STAGE DOWNLOAD_HTTP "<<response.status<<"\nOAUTH_STAGE DOWNLOAD_CLASS "<<downloadErrorClass(response)<<"\n";
    auto unchanged=[&]{DropboxGrant current;return stable(kf.n,*kp,ks)&&stable(rf.n,receipt,rs)&&stable(lock.n,*pp,st)&&readDropboxGrant(*pp,hash,current)&&dropboxGrantText(current)==dropboxGrantText(g)&&pauseState(*pp,hash)==paused&&!(stop&&stop());};
    if(response.status!=200||response.bytes<44||digestFile(stage.n,response.bytes)!=last.hash||!unchanged())return refuse();
    if(restoring){
        if(!privateDir(target->dir.n)||!absent(*target))return refuse();
        Fd bundle(openat(target->dir.n,".",O_TMPFILE|O_RDWR|O_CLOEXEC,0600));Hash digest{};
        if(bundle.n<0||!crypt(stage.n,bundle.n,key,response.bytes,false,digest,stop)||!unchanged())return refuse();
        TreeStage tree(*target);TreeState state{bundle.n,0,0,0,{},stop,{},{}};
        if(!tree.make()||!unpackTree(state,tree.fd.n)||!unchanged()||!tree.publishTree())return refuse();
        out<<"Selected Dropbox snapshot restored and authenticated. SHA256: "<<last.hash<<"\nNo upload or deletion performed.\n";return 0;
    }
    if(!authenticatedTree(stage.n,pp->dir.n,key,response.bytes,stop)||!unchanged())return refuse();
    out<<"Current Dropbox ciphertext and authenticated directory structure verified. SHA256: "<<last.hash<<"\nNo upload or deletion performed.\n";return 0;
}
int verifyDropboxSchedule(const std::string& path,std::istream& in,std::ostream& out,const std::function<bool()>& stop,const std::string& selected){return recoverDropboxSchedule(path,in,out,stop,selected,{});}
int restoreDropboxSchedule(const std::string& path,const std::string& selected,const std::string& dest,std::istream& in,std::ostream& out,const std::function<bool()>& stop){if(dest.empty()||!validHash(selected))return 4;return recoverDropboxSchedule(path,in,out,stop,selected,dest);}

// Portable recovery metadata: no credentials, source paths, or key bytes.
namespace {
struct RecoveryTicket {std::string account,archive;std::uint64_t epoch=0;};
std::string ticketBody(const RecoveryTicket& t){return "SPDROPBOXRECOVERY1\n"+t.account+"\n"+t.archive+"\n"+std::to_string(t.epoch)+"\n";}
std::string ticketMac(const RecoveryTicket& t,const Key& key){
    constexpr char label[]="SysPulse Dropbox recovery ticket MAC v1";
    Key derived;unsigned n=0;Hash mac{};
    if(!HMAC(EVP_sha256(),key.bytes.data(),key.bytes.size(),reinterpret_cast<const unsigned char*>(label),sizeof(label)-1,derived.bytes.data(),&n)||n!=32)return {};
    const auto body=ticketBody(t);
    if(!HMAC(EVP_sha256(),derived.bytes.data(),derived.bytes.size(),reinterpret_cast<const unsigned char*>(body.data()),body.size(),mac.data(),&n)||n!=32)return {};
    return hex(mac.data(),mac.size());
}
bool ticketAccount(const std::string& s){return s.size()==43&&std::all_of(s.begin(),s.end(),[](char c){return (c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-'||c=='_';});}
bool readTicket(const std::string& text,const Key& key,RecoveryTicket& t){
    std::istringstream in(text);std::string magic,epoch,mac;
    if(!std::getline(in,magic)||magic!="SPDROPBOXRECOVERY1"||!std::getline(in,t.account)||!ticketAccount(t.account)||!std::getline(in,t.archive)||!validHash(t.archive)||!std::getline(in,epoch)||!decimal(epoch,t.epoch)||!t.epoch||!std::getline(in,mac)||!validHash(mac)||text!=ticketBody(t)+mac+"\n")return false;
    const auto expected=ticketMac(t,key);return expected.size()==64&&CRYPTO_memcmp(expected.data(),mac.data(),64)==0;
}
Fd recoveryKey(const Parent& kp,struct stat& ks,Key& key,const std::string& pin={}){
    if(!privateDir(kp.dir.n))return Fd{};
    auto f=input(kp,ks,32);
    if(f.n<0||ks.st_size!=32||(ks.st_mode&0777)!=0600||(!pin.empty()&&(digestFile(f.n,32)!=pin||lseek(f.n,0,SEEK_SET)<0))||!readAll(f.n,key.bytes.data(),32)||!stable(f.n,kp,ks))return Fd{};
    return f;
}
}
int exportDropboxRecoveryTicket(const std::string& path,const std::string& selected,const std::string& dest,std::istream& in,std::ostream& out,const std::function<bool()>& stop){
    auto refuse=[&]{out<<"Recovery ticket export refused. No remote operation.\n";return 4;};
    auto target=parent(dest);std::unique_ptr<Parent> pp;Fd lock;struct stat st{};LocalProfile p;std::string hash;DropboxGrant g;LocalReceipt latest,chosen;std::vector<LocalReceipt> all;
    if(!ordinary()||!validHash(selected)||!target||!privateDir(target->dir.n)||!absent(*target)||!openProfile(path,pp,lock,st,p,hash)||!readDropboxGrant(*pp,hash,g)||!scanLocalReceipts(*pp,latest,stop,&all))return refuse();
    auto grant=dropboxGrantHash(g);const auto paused=pauseState(*pp,hash);const auto now=std::time(nullptr);
    if(!validHash(grant)||!ticketAccount(g.account)||paused<0||now<=0||latest.epoch>static_cast<std::uint64_t>(now))return refuse();
    unsigned count=0;for(const auto& r:all){if(stop&&stop())return refuse();const auto state=dropboxReceiptState(*pp,hash,grant,r);if(state<0)return refuse();if(state==1&&r.hash==selected){chosen=r;++count;}}
    if(count!=1)return refuse();
    auto receipt=dropboxReceiptFor(*pp,chosen,grant);struct stat rs{},ks{};auto rf=input(receipt,rs,16384);auto kp=parent(p.key);Key key;
    if(!kp||rf.n<0||(rs.st_mode&0777)!=0600||boundedText(rf.n,rs.st_size)!=dropboxReceiptEvidence(hash,grant,chosen)||!stable(rf.n,receipt,rs))return refuse();
    auto kf=recoveryKey(*kp,ks,key,p.keyHash);if(kf.n<0)return refuse();
    RecoveryTicket ticket{g.account,chosen.hash,chosen.epoch};auto mac=ticketMac(ticket,key);if(!validHash(mac))return refuse();
    out<<"Export portable recovery ticket. Store it separately from the recovery key. Historical evidence only. Type EXPORT DROPBOX RECOVERY\n"<<std::flush;
    std::string answer;if(!std::getline(in,answer)||answer!="EXPORT DROPBOX RECOVERY"||(stop&&stop()))return 2;
    DropboxGrant current;if(!stable(kf.n,*kp,ks)||!stable(rf.n,receipt,rs)||!stable(lock.n,*pp,st)||!readDropboxGrant(*pp,hash,current)||dropboxGrantText(current)!=dropboxGrantText(g)||pauseState(*pp,hash)!=paused||!newText(*target,ticketBody(ticket)+mac+"\n"))return refuse();
    out<<"Portable recovery ticket exported. No key or credential included. Current remote availability not verified.\n";return 0;
}
int recoverDropboxTicket(const std::string& id,const std::string& path,const std::string& keyPath,const std::string& dest,std::istream& in,std::ostream& out,const std::function<bool()>& stop){
    auto refuse=[&]{out<<"Portable Dropbox recovery refused; no restoration certified.\n";return 4;};
    if(!ordinary()||!profileId(id)||(stop&&stop()))return refuse();
    auto tp=parent(path),kp=parent(keyPath),target=parent(dest);struct stat ts{},ks{};Key key;
    if(!tp||!kp||!target||!privateDir(tp->dir.n)||!privateDir(target->dir.n)||!absent(*target))return refuse();
    auto tf=input(*tp,ts,1024);auto kf=recoveryKey(*kp,ks,key);RecoveryTicket ticket;
    if(tf.n<0||(ts.st_mode&0777)!=0600||kf.n<0||!readTicket(boundedText(tf.n,ts.st_size),key,ticket)||!stable(tf.n,*tp,ts))return refuse();
    out<<"Restore a portable Dropbox snapshot using the selected same-account OAuth profile into a NEW private directory. Type RESTORE DROPBOX RECOVERY\n"<<std::flush;
    std::string answer;if(!std::getline(in,answer)||answer!="RESTORE DROPBOX RECOVERY"||(stop&&stop()))return 2;
    auto lock=lockOAuth(id);OAuthAccount a;a.id=id;a.report=&out;
    if(lock.n<0||!loadOAuth(a)||challenge(a.client+"\n"+a.account)!=ticket.account||!refreshOAuth(a,stop))return refuse();
    auto unchanged=[&]{return stable(tf.n,*tp,ts)&&stable(kf.n,*kp,ks)&&privateDir(target->dir.n)&&absent(*target)&&!(stop&&stop());};
    Fd stage(openat(target->dir.n,".",O_TMPFILE|O_RDWR|O_CLOEXEC,0600));if(stage.n<0||!unchanged())return refuse();
    Response response;response.fd=stage.n;response.limit=dropboxCap;
    if(!getObject(a,ticket.archive,response,stop))return refuse();
    out<<"OAUTH_STAGE DOWNLOAD_HTTP "<<response.status<<"\nOAUTH_STAGE DOWNLOAD_CLASS "<<downloadErrorClass(response)<<"\n";
    if(response.status!=200||response.bytes<44||digestFile(stage.n,response.bytes)!=ticket.archive||!unchanged())return refuse();
    Fd bundle(openat(target->dir.n,".",O_TMPFILE|O_RDWR|O_CLOEXEC,0600));Hash digest{};
    if(bundle.n<0||!crypt(stage.n,bundle.n,key,response.bytes,false,digest,stop)||!unchanged())return refuse();
    TreeStage tree(*target);TreeState state{bundle.n,0,0,0,{},stop,{},{}};
    if(!tree.make()||!unpackTree(state,tree.fd.n)||!unchanged()||!tree.publishTree())return refuse();
    out<<"Portable Dropbox snapshot restored and authenticated. SHA256: "<<ticket.archive<<"\nNo upload or deletion performed.\n";return 0;
}
