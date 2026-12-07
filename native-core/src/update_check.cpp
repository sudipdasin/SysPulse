// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/update_check.hpp"
#include "syspulse/native/backup_policy.hpp"
#include "syspulse/native/archive_admission.hpp"
#include "syspulse/native/update_policy.hpp"
#include "syspulse/native/update_journal.hpp"
#include <sys/statvfs.h>
#include "syspulse/native/admin_session.hpp"
#include <array>
#include <algorithm>
#include <charconv>
#include <chrono>
#include <fstream>
#include <iostream>
#include <set>
#include <regex>
#include <sys/file.h>
#include <map>
#include <sstream>
#include <thread>
#include <vector>
#include <cerrno>
#include <fcntl.h>
#include <spawn.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
namespace syspulse::native {
namespace {
using Path=std::filesystem::path;
constexpr auto maxMetadata=262144u;
constexpr char keyPath[]="/usr/share/syspulse-native-preview/update-keys/alpha.gpg";
constexpr char feed[]="https://raw.githubusercontent.com/sudipdasin/SysPulse/updates-native/";
struct Work {Path path;Work(){char name[]="/tmp/syspulse-update-XXXXXX";if(auto p=mkdtemp(name))path=p;}~Work(){std::error_code ec;if(!path.empty())std::filesystem::remove_all(path,ec);}};
// Reject non-regular files before reading, and detect changes on the opened object.
std::optional<std::string> read(const Path& p,std::size_t limit){
    const int fd=open(p.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
    if(fd<0)return {};
    struct stat before{},after{};std::optional<std::string> result;
    if(!fstat(fd,&before)&&S_ISREG(before.st_mode)&&before.st_size>=0&&static_cast<std::uintmax_t>(before.st_size)<=limit){
        std::string data;std::array<char,4096> b{};bool ok=true;
        for(;;){const auto n=::read(fd,b.data(),b.size());if(n<0&&errno==EINTR)continue;if(n<0||static_cast<std::size_t>(n)>limit-data.size()){ok=false;break;}if(!n)break;data.append(b.data(),static_cast<std::size_t>(n));}
        if(ok&&!fstat(fd,&after)&&before.st_size==after.st_size&&data.size()==static_cast<std::size_t>(before.st_size)&&before.st_mtim.tv_sec==after.st_mtim.tv_sec&&before.st_mtim.tv_nsec==after.st_mtim.tv_nsec&&before.st_ctim.tv_sec==after.st_ctim.tv_sec&&before.st_ctim.tv_nsec==after.st_ctim.tv_nsec)result=std::move(data);
    }
    close(fd);return result;
}
bool write(const Path& p,std::string_view bytes){
    const int fd=open(p.c_str(),O_WRONLY|O_CREAT|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC,0600);
    if(fd<0)return false;
    struct stat st{};bool ok=!fstat(fd,&st)&&S_ISREG(st.st_mode)&&st.st_uid==geteuid()&&st.st_nlink==1&&fchmod(fd,0600)==0&&ftruncate(fd,0)==0;
    while(ok&&!bytes.empty()){auto n=::write(fd,bytes.data(),bytes.size());if(n<0&&errno==EINTR)continue;if(n<=0){ok=false;break;}bytes.remove_prefix(static_cast<std::size_t>(n));}
    return close(fd)==0&&ok;
}
int run(std::vector<std::string> args,const Path& output,int timeout){
    if(timeout<1)return -1;
    auto bytes=captureUpdateInspection(std::move(args),static_cast<unsigned>(timeout));
    if(!bytes)return -1;
    if(output=="/dev/null")return 0;
    // All other destinations are created inside private update workspaces.
    return write(output,*bytes)?0:-1;
}
std::string sha(std::string_view bytes){std::array<unsigned char,SHA256_DIGEST_LENGTH> d{};if(!SHA256(reinterpret_cast<const unsigned char*>(bytes.data()),bytes.size(),d.data()))return {};const char hex[]="0123456789abcdef";std::string s;for(auto c:d){s+=hex[c>>4];s+=hex[c&15];}return s;}
std::optional<std::time_t> date(const std::string& s){std::tm tm{};auto* end=strptime(s.c_str(),"%a, %d %b %Y %H:%M:%S GMT",&tm);if(!end||*end)return {};auto t=timegm(&tm);std::array<char,80> out{};std::tm normalized{};if(!gmtime_r(&t,&normalized)||!strftime(out.data(),out.size(),"%a, %d %b %Y %H:%M:%S GMT",&normalized)||s!=out.data())return {};return t;}
bool hex64(std::string_view s){return s.size()==64&&std::all_of(s.begin(),s.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');});}
std::optional<std::array<unsigned,5>> nativeVersion(std::string_view s){
    std::array<unsigned,5> p{};const std::array<std::string_view,4> sep={".",".","~native.r","+preview"};
    for(std::size_t i=0;i<p.size();++i){auto start=s.data();std::size_t n=0;while(n<s.size()&&s[n]>='0'&&s[n]<='9')++n;if(!n||n>6||(n>1&&s[0]=='0'))return {};auto rc=std::from_chars(start,start+n,p[i]);if(rc.ec!=std::errc{})return {};s.remove_prefix(n);if(i<sep.size()){if(s.substr(0,sep[i].size())!=sep[i])return {};s.remove_prefix(sep[i].size());}}
    if(!s.empty()||p[3]==0||p[4]==0)return {};
    return p;
}
UpdateCheck failure(std::string why,bool authenticated=false){return {authenticated,false,{},std::move(why),{},{},{},0,{},{},0};}
// The signed Release binds the one exact Packages object. No fallback to unsigned metadata.
UpdateCheck inspect(const std::string& release,const std::string& index,const std::string& installed,std::time_t now,bool bootstrap=false){
    std::map<std::string,std::string> fields;std::istringstream rows(release);std::string line,digest;std::size_t count=0;bool section=false,found=false;
    while(std::getline(rows,line)){if(line.empty())continue;if(line.front()==' '||line.front()=='\t'){if(!section)continue;std::istringstream row(line);std::string d,name,extra;std::size_t size=0;if(!(row>>d>>size>>name)||(row>>extra))return failure("Malformed signed metadata.");if(name=="Packages"){if(found||!hex64(d))return failure("Ambiguous signed index.");found=true;digest=d;count=size;}continue;}
        auto pos=line.find(':');if(pos==line.npos||!fields.emplace(line.substr(0,pos),pos+2<=line.size()?line.substr(pos+2):"").second)return failure("Ambiguous signed release fields.");section=line=="SHA256:";}
    if(!found||count!=index.size()||sha(index)!=digest)return failure("Signed package index digest or size mismatch.");
    if(fields["Origin"]!="SysPulse Community"||fields["Label"]!="SysPulse"||fields["Architectures"]!="amd64")return failure("Wrong signed repository identity.");
    auto issued=date(fields["Date"]),expires=date(fields["Valid-Until"]);if(!issued||!expires||*issued>now+300||*expires<=now||*expires<*issued||*expires-*issued>2592000||now-*issued>2592000)return failure("Signed repository metadata expired or not yet valid.");
    const auto current=nativeVersion(installed);if(!current)return failure("Current native package version unsupported.",true);
    if(fields["Suite"]!="native")return failure("Authenticated feed is not the native update channel. Legacy packages are refused.",true);
    std::map<std::string,std::string> entry;std::istringstream in(index);std::optional<std::array<unsigned,5>> best;std::string version,filename,packageDigest,previousFilename,previousDigest;std::size_t packageBytes=0,previousBytes=0;std::set<std::array<unsigned,5>> seen;bool malformed=false;
    auto finish=[&]{if(entry["Package"]=="syspulse-native-preview"){
        if(entry["Architecture"]!="amd64"||!hex64(entry["SHA256"])||!nativeVersion(entry["Version"])||entry["Filename"]!="pool/"+entry["Version"]+".deb"){malformed=true;return;}
        auto v=nativeVersion(entry["Version"]);std::size_t size=0;const auto& raw=entry["Size"];auto parsed=std::from_chars(raw.data(),raw.data()+raw.size(),size);
        if(!seen.insert(*v).second||parsed.ec!=std::errc{}||parsed.ptr!=raw.data()+raw.size()||size==0||size>64u*1024u*1024u){malformed=true;return;}
        if(*v==*current){previousFilename=entry["Filename"];previousDigest=entry["SHA256"];previousBytes=size;}
        if(!best||*best<*v){best=v;version=entry["Version"];filename=entry["Filename"];packageDigest=entry["SHA256"];packageBytes=size;}}
        entry.clear();};
    while(std::getline(in,line)){if(line.empty()){finish();continue;}if(line.front()==' '||line.front()=='\t')continue;auto p=line.find(": ");if(p==line.npos||!entry.emplace(line.substr(0,p),line.substr(p+2)).second)return failure("Malformed signed package index.",true);}finish();
    if(malformed)return failure("Invalid or ambiguous native package entry.",true);
    if(!best)return failure("Authenticated feed contains no matching native amd64 package. Legacy packages are refused.",true);
    // Bootstrap admission is deliberately separate from an installed-version update.
    // Never issue an update token or permit a package mutation from this branch.
    if(bootstrap){if(*best!=*current)return failure("Reviewed initial native version is not the latest authenticated native version.",true);
        return {true,true,version,"Authenticated initial native candidate; installation is not authorized.",{},filename,packageDigest,packageBytes,{},{},0,*issued,sha(release)};}
    if(*best<=*current)return {true,false,version,"No newer native version in authenticated feed.",{},{},{},0,{},{},0};
    if(!previousBytes)return {true,false,version,"Newer native version exists, but the signed recovery package for the installed version is missing. Installation refused.",{},{},{},0,{},{},0};
    const auto token=sha(installed+"\n"+version+"\n"+filename+"\n"+packageDigest+"\n"+std::to_string(packageBytes)+"\n"+previousFilename+"\n"+previousDigest+"\n"+std::to_string(previousBytes));
    return {true,true,version,"Authenticated native update available. Review before installing.",token,filename,packageDigest,packageBytes,previousFilename,previousDigest,previousBytes,*issued,sha(release)};
}
bool snapshotKeyMatches(std::string_view bytes){
#ifdef SYSPULSE_TEST_UPDATE_PIN
    return sha(bytes)==SYSPULSE_TEST_UPDATE_PIN;
#else
    return alphaKeyMatches(bytes);
#endif
}
bool secureInstalledKey(const Path& p){struct stat s{};if(lstat(p.c_str(),&s)||!S_ISREG(s.st_mode)||s.st_uid!=0||(s.st_mode&0022))return false;for(auto parent=p.parent_path();!parent.empty();parent=parent.parent_path()){if(lstat(parent.c_str(),&s)||!S_ISDIR(s.st_mode)||s.st_uid!=0||(s.st_mode&0022))return false;if(parent==parent.root_path())break;}return true;}
}
namespace {
UpdateCheck verifySnapshot(const Path& key,const Path& inrelease,const Path& packages,const std::string& installed,std::time_t now,bool bootstrap){
    auto k=read(key,65536),r=read(inrelease,maxMetadata),p=read(packages,maxMetadata);if(!k||!r||!p||!snapshotKeyMatches(*k))return failure("Missing or incorrect pinned update key or metadata.");
    Work work;if(work.path.empty()||!write(work.path/"key.gpg",*k)||!write(work.path/"InRelease",*r))return failure("Cannot create private verification workspace.");
    if(run({"/usr/bin/gpgv","--status-fd","1","--homedir",work.path.string(),"--keyring",(work.path/"key.gpg").string(),"--output",(work.path/"Release").string(),(work.path/"InRelease").string()},work.path/"signature-status",15)!=0)return failure("Signed metadata authentication failed.");
    auto signature=read(work.path/"signature-status",65536);if(!signature)return failure("Signature status unavailable.");
    std::istringstream statuses(*signature);std::string row;unsigned good=0,valid=0;
    while(std::getline(statuses,row)){if(row.rfind("[GNUPG:] GOODSIG ",0)==0)++good;else if(row.rfind("[GNUPG:] VALIDSIG ",0)==0)++valid;else for(auto rejected:{"EXPKEYSIG","EXPSIG","REVKEYSIG","KEYEXPIRED","SIGEXPIRED","BADSIG","ERRSIG","NO_PUBKEY"})if(row.rfind(std::string("[GNUPG:] ")+rejected,0)==0)return failure("Signing key or signature expired, revoked or invalid.");}
    if(good!=1||valid!=1)return failure("Expected exactly one valid signature.");
    auto verified=read(work.path/"Release",maxMetadata);if(!verified)return failure("Authenticated release unavailable.");return inspect(*verified,*p,installed,now,bootstrap);
}
}
UpdateCheck verifyNativeSnapshot(const Path& key,const Path& inrelease,const Path& packages,const std::string& installed,std::time_t now){return verifySnapshot(key,inrelease,packages,installed,now,false);}
UpdateCheck verifyNativeBootstrapSnapshot(const Path& key,const Path& inrelease,const Path& packages,const std::string& expected,std::time_t now){return verifySnapshot(key,inrelease,packages,expected,now,true);}
namespace {
std::optional<std::string> installedVersion(const Path& work){
    if(run({"/usr/bin/dpkg-query","-W","-f=${db:Status-Status} ${Version} ${Architecture}","syspulse-native-preview"},work/"installed",5)!=0)return {};
    auto data=read(work/"installed",256);std::string status,version,arch,extra;std::istringstream input(data?*data:"");if(!(input>>status>>version>>arch)||(input>>extra)||status!="installed"||arch!="amd64"||!nativeVersion(version))return {};return version;
}
bool fetch(const Path& target,const std::string& name,std::size_t limit){return run({"/usr/bin/curl","--disable","--fail","--silent","--show-error","--proto","=https","--tlsv1.2","--max-time","30","--retry","2","--retry-max-time","30","--max-filesize",std::to_string(limit),"--output",target.string(),std::string(feed)+name},"/dev/null",35)==0;}
UpdateCheck retrieve(const Path& work,const std::string& version){
    if(!secureInstalledKey(keyPath))return failure("Package-managed signing key unavailable or unsafe.");
    auto key=read(keyPath,65536);if(!key||!alphaKeyMatches(*key))return failure("Installed signing key failed pinned trust validation.");
    for(auto name:{"InRelease","Packages"})if(!fetch(work/name,name,maxMetadata))return failure("Native signed update channel unavailable. No changes made.");
    return verifyNativeSnapshot(keyPath,work/"InRelease",work/"Packages",version,std::time(nullptr));
}
}
UpdateCheck discoverNativeUpdate(){
    if(getuid()==0||getuid()!=geteuid())return failure("Update discovery requires an ordinary desktop account.");
    Work w;if(w.path.empty())return failure("Cannot create private update workspace.");
    auto version=installedVersion(w.path);if(!version)return failure("Native preview is not installed as a supported Debian package. Source builds cannot self-update.");
    return retrieve(w.path,*version);
}
std::string checkNativeUpdate(){auto r=discoverNativeUpdate();return r.reason+(r.version.empty()?"":" Version: "+r.version);}
bool nativePayloadMatches(const UpdateCheck& r,const Path& p){
    if(!r.authenticated||!r.newer||!r.bytes||r.bytes>64u*1024u*1024u||!hex64(r.digest))return false;
    auto data=read(p,r.bytes);return data&&data->size()==r.bytes&&sha(*data)==r.digest;
}
// Recheck the exact retained release evidence and both packages at the final mutation boundary.
// Historical recovery callers supply the recorded acceptance time, never wall time for a new update.
bool nativeRetainedUpdateMatches(const UpdateCheck& reviewed,const Path& key,const Path& inrelease,const Path& packages,const Path& previous,const Path& candidate,const std::string& installed,std::time_t at){
    if(!reviewed.authenticated||!reviewed.newer||reviewed.token.empty())return false;
    auto verified=verifyNativeSnapshot(key,inrelease,packages,installed,at);
    if(!verified.authenticated||!verified.newer||verified.token!=reviewed.token||verified.releaseDigest!=reviewed.releaseDigest||verified.issued!=reviewed.issued||verified.version!=reviewed.version)return false;
    auto prior=verified;prior.digest=verified.previousDigest;prior.bytes=verified.previousBytes;
    return nativePayloadMatches(verified,candidate)&&nativePayloadMatches(prior,previous);
}
namespace {
constexpr std::array<std::string_view,9> criticalFiles{{
    "usr/bin/syspulse-native-preview","usr/bin/syspulse-native-inspect","usr/bin/syspulse-native-sample",
    "usr/bin/syspulse-native-admin-session","usr/bin/syspulse-native-memory-helper","usr/bin/syspulse-native-package-helper",
    "usr/bin/syspulse-native-update-helper","usr/share/polkit-1/actions/org.syspulse.native.admin-session.policy",
    "usr/share/syspulse-native-preview/update-keys/alpha.gpg"}};
constexpr std::array<std::string_view,7> ancillaryFiles{{
    "usr/share/applications/syspulse-native-preview.desktop",
    "usr/share/doc/syspulse-native-preview/BUILD-TESTS.txt",
    "usr/share/doc/syspulse-native-preview/COPYING",
    "usr/share/doc/syspulse-native-preview/README.Debian",
    "usr/share/doc/syspulse-native-preview/copyright",
    "usr/share/doc/syspulse-native-preview/gcc-runtime-copyright",
    "usr/share/icons/hicolor/scalable/apps/syspulse-native-preview.svg"}};
constexpr std::array<std::string_view,2> setupFiles{{"usr/bin/syspulse-native-setup","usr/share/applications/syspulse-native-setup.desktop"}};
bool hasSetup(const Path& root){struct stat st{};return lstat((root/setupFiles[0]).c_str(),&st)==0;}
std::set<Path> payloadPaths(bool setup=false){std::set<Path> files;for(auto name:criticalFiles)files.emplace(name);for(auto name:ancillaryFiles)files.emplace(name);if(setup)for(auto name:setupFiles)files.emplace(name);return files;}
// The current preview package has a fixed, reviewed footprint. No additional paths,
// hardlinks, symlinks, special files or unsafe modes may enter an update transaction.
bool fullLayout(const Path& root){
    auto files=payloadPaths(hasSetup(root));std::set<Path> dirs;
    for(const auto& f:files)for(auto d=f.parent_path();!d.empty();d=d.parent_path())dirs.insert(d);
    struct stat st{};if(lstat(root.c_str(),&st)||!S_ISDIR(st.st_mode)||st.st_uid!=geteuid()||(st.st_mode&0022))return false;
    std::error_code ec;for(std::filesystem::recursive_directory_iterator it(root,ec),end;!ec&&it!=end;it.increment(ec)){
        auto rel=it->path().lexically_relative(root);if(lstat(it->path().c_str(),&st)||st.st_uid!=geteuid())return false;
        if(S_ISDIR(st.st_mode)){if(!dirs.erase(rel)||(st.st_mode&07777)!=0755)return false;}
        else {const mode_t mode=rel.parent_path()==Path("usr/bin")?0755:0644;if(!files.erase(rel)||!S_ISREG(st.st_mode)||st.st_nlink!=1||(st.st_mode&07777)!=mode||st.st_size<=0)return false;}
    }
    return !ec&&files.empty()&&dirs.empty();
}
bool plainPath(const Path& root,std::string_view relative){
    auto p=root;const Path rel(relative);struct stat st{};
    if(lstat(p.c_str(),&st)||!S_ISDIR(st.st_mode))return false;
    for(auto it=rel.begin();it!=rel.end();++it){p/=*it;auto next=it;++next;if(lstat(p.c_str(),&st)||(next==rel.end()?!S_ISREG(st.st_mode):!S_ISDIR(st.st_mode)))return false;}
    return true;
}
struct UpdateLock {
    int fd=-1;
    ~UpdateLock(){if(fd>=0)close(fd);}
    bool acquire(){
        struct stat st{};if(lstat("/run",&st)||!S_ISDIR(st.st_mode)||st.st_uid!=0||(st.st_mode&0022))return false;
        fd=open("/run/syspulse-native-update.lock",O_CREAT|O_RDWR|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC,0600);
        return fd>=0&&!fstat(fd,&st)&&S_ISREG(st.st_mode)&&st.st_uid==0&&(st.st_mode&07777)==0600&&st.st_nlink==1&&!flock(fd,LOCK_EX|LOCK_NB);
    }
};
}
bool nativeRecoveryMatches(const Path& installedRoot,const Path& recoveryRoot){
    for(const auto name:criticalFiles){
        if(!plainPath(installedRoot,name)||!plainPath(recoveryRoot,name))return false;
        auto current=read(installedRoot/name,64u*1024u*1024u),prior=read(recoveryRoot/name,64u*1024u*1024u);
        if(!current||!prior||current->empty()||*current!=*prior)return false;
    }
    return true;
}
bool nativeCandidateLayout(const Path& root){
    if(!fullLayout(root))return false;
    for(std::size_t i=0;i<criticalFiles.size();++i){
        const auto name=criticalFiles[i];if(!plainPath(root,name))return false;
        struct stat st{};if(lstat((root/name).c_str(),&st)||st.st_nlink!=1||(st.st_mode&07022)||st.st_size<=0)return false;
        if(i<7&&((st.st_mode&0111)!=0111))return false;
    }
    const auto key=read(root/criticalFiles.back(),65536);return key&&alphaKeyMatches(*key);
}
bool nativeFullPayloadMatches(const Path& installedRoot,const Path& expectedRoot,uid_t installedOwner){
    if(!fullLayout(expectedRoot))return false;
    for(const auto& name:payloadPaths(hasSetup(expectedRoot))){
        if(!plainPath(installedRoot,name.string()))return false;
        for(auto parent=(installedRoot/name).parent_path();;parent=parent.parent_path()){
            struct stat dir{};if(lstat(parent.c_str(),&dir)||!S_ISDIR(dir.st_mode)||dir.st_uid!=installedOwner||(dir.st_mode&0022))return false;
            if(parent==installedRoot)break;
            if(parent.empty()||parent==parent.root_path())return false;
        }
        struct stat a{},b{};if(lstat((installedRoot/name).c_str(),&a)||lstat((expectedRoot/name).c_str(),&b)||a.st_uid!=installedOwner||a.st_nlink!=1||(a.st_mode&07777)!=(b.st_mode&07777))return false;
        auto actual=read(installedRoot/name,64u*1024u*1024u),expected=read(expectedRoot/name,64u*1024u*1024u);
        if(!actual||!expected||*actual!=*expected)return false;
    }
    return true;
}
bool nativeFullPayloadMatches(const Path& installedRoot,const Path& expectedRoot){return nativeFullPayloadMatches(installedRoot,expectedRoot,geteuid());}
bool nativePackageLockFree(const Path& file,uid_t owner){
    int fd=open(file.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
    if(fd<0)return errno==ENOENT;
    struct stat st{};struct flock f{};f.l_type=F_WRLCK;f.l_whence=SEEK_SET;
    const bool ok=!fstat(fd,&st)&&S_ISREG(st.st_mode)&&st.st_uid==owner&&st.st_nlink==1&&!(st.st_mode&0022)&&fcntl(fd,F_GETLK,&f)==0&&f.l_type==F_UNLCK;
    close(fd);return ok;
}
bool nativeUpdatePlanMatches(std::string_view output,std::string_view version,bool downgrade,std::string_view previous){
    if(!nativeVersion(version)||output.size()>65536)return false;
    if(!previous.empty()){auto a=nativeVersion(previous),b=nativeVersion(version);if(!a||!b||(downgrade?*a<=*b:*a>=*b))return false;}
    if(output.find('\0')!=output.npos)return false;
    std::istringstream in{std::string(output)};std::string line;unsigned inst=0,conf=0,summary=0;
    const std::regex change(R"(^(Inst|Conf) (syspulse-native-preview(:amd64)?)( \[[^\]\r\n]+\])? \(([^ \t()]+) [^\r\n()]+ \[amd64\]\)$)");
    const std::regex totals(downgrade?R"(^0 upgraded, 0 newly installed, 1 downgraded, 0 to remove and [0-9]+ not upgraded\.$)":R"(^1 upgraded, 0 newly installed, 0 to remove and [0-9]+ not upgraded\.$)");
    while(std::getline(in,line)){
        if(line.size()>4096)return false;
        if(line.rfind("Remv ",0)==0||line.rfind("Purg ",0)==0)return false;
        if(line.rfind("Inst ",0)==0||line.rfind("Conf ",0)==0){
            std::smatch row;if(!std::regex_match(line,row,change)||row[5].str()!=version)return false;
            if(row[1]=="Inst"){if(inst||conf||!row[4].matched||(!previous.empty()&&row[4].str()!=" ["+std::string(previous)+"]"))return false;++inst;}
            else {if(inst!=1||conf||row[4].matched)return false;++conf;}
        }
        if(line.find(" upgraded, ")!=line.npos){if(!std::regex_match(line,totals))return false;++summary;}
    }return inst==1&&conf==1&&summary==1;
}
namespace {
const Path journalHome="/var/lib/syspulse-native-update";
bool trustedStateParent(){struct stat st{};for(auto p:{"/","/var","/var/lib"})if(lstat(p,&st)||!S_ISDIR(st.st_mode)||st.st_uid!=0||(st.st_mode&0022))return false;return true;}
bool diskReady(const Path& p,std::uint64_t bytes){struct statvfs s{};return !statvfs(p.c_str(),&s)&&!(s.f_flag&ST_RDONLY)&&s.f_frsize&&s.f_bavail>=bytes/s.f_frsize+1&&s.f_favail>64;}
bool packageManagerIdle(){return nativePackageLockFree("/var/lib/dpkg/lock",0)&&nativePackageLockFree("/var/lib/dpkg/lock-frontend",0);}
bool packageHealthy(const Path& w){return packageManagerIdle()&&run({"/usr/bin/dpkg","--audit"},w/"audit",15)==0&&read(w/"audit",65536)==std::optional<std::string>("")&&packageManagerIdle();}
bool durableCopy(const Path& from,const Path& to){std::error_code ec;if(!std::filesystem::copy_file(from,to,std::filesystem::copy_options::none,ec))return false;int f=open(to.c_str(),O_RDONLY|O_NOFOLLOW|O_CLOEXEC);bool ok=f>=0&&fchmod(f,0600)==0&&fsync(f)==0;if(f>=0)close(f);return ok;}
bool safeArchive(const Path& p){struct stat st{};return !lstat(p.c_str(),&st)&&S_ISDIR(st.st_mode)&&st.st_uid==0&&(st.st_mode&0777)==0700;}
bool writePhase(const Path& archive,const UpdateJournal& j){return persistUpdateJournal(archive,0,j)&&persistUpdateJournal(journalHome,0,j);}
bool packageMutation(const Path& file,bool rollback,int transactionLock){if(!packageManagerIdle()||!adminTrustedExecutable("/usr/bin/dpkg")||transactionLock<0)return false;auto name=file.string();auto child=fork();if(child<0)return false;if(child==0){if(fcntl(transactionLock,F_SETFD,0)<0)_exit(126);char path[]="PATH=/usr/bin:/usr/sbin:/bin:/sbin",lang[]="LC_ALL=C",home[]="HOME=/root";char* env[]={path,lang,home,nullptr};char executable[]="/usr/bin/dpkg",install[]="--install",allow[]="--force-downgrade",deny[]="--no-force-downgrade";char* args[]={executable,rollback?allow:deny,install,name.data(),nullptr};execve(executable,args,env);_exit(127);}int status{};pid_t waited;do{waited=waitpid(child,&status,0);}while(waited<0&&errno==EINTR);return waited==child&&WIFEXITED(status)&&WEXITSTATUS(status)==0;}
ArchiveLayout controlLayout(){return {{"./",{true,0755,0}},{"./control",{false,0644,65536}},{"./md5sums",{false,0644,65536,false}}};}
ArchiveLayout payloadArchiveLayout(){ArchiveLayout layout{{"./",{true,0755,0}}};for(const auto& f:payloadPaths(true)){const bool required=std::none_of(setupFiles.begin(),setupFiles.end(),[&](auto name){return f==Path(name);});const bool bin=f.parent_path()==Path("usr/bin");layout.emplace("./"+f.string(),ArchiveMember{false,bin?0755u:0644u,bin?8u*1024u*1024u:256u*1024u,required});for(auto d=f.parent_path();!d.empty();d=d.parent_path())layout.emplace("./"+d.string()+"/",ArchiveMember{true,0755,0});}return layout;}
// The reviewed native package has a narrow control vocabulary. In particular,
// Replaces/Breaks/Conflicts and Essential/Protected must never be admitted just
// because the file list and version match. Future fields require explicit review.
bool safeControlFields(std::string_view data){
    if(data.empty()||data.size()>65536||data.back()!='\n')return false;
    for(unsigned char c:data)if((c<32&&c!='\n')||c==127)return false;
    const std::set<std::string> allowed{"package","version","architecture","maintainer","section","priority","installed-size","depends","recommends","suggests","homepage","description"};
    std::set<std::string> seen;std::string previous;
    while(!data.empty()){
        const auto n=data.find('\n');if(n==data.npos)return false;
        const auto line=data.substr(0,n);data.remove_prefix(n+1);
        if(line.empty())return false;
        if(line.front()==' '){if(previous!="description")return false;continue;}
        const auto colon=line.find(": ");if(colon==line.npos||colon+2==line.size())return false;
        std::string field(line.substr(0,colon));for(auto& c:field)if(c>='A'&&c<='Z')c=static_cast<char>(c-'A'+'a');
        if(!allowed.count(field)||!seen.insert(field).second)return false;
        previous=std::move(field);
    }
    return seen.count("package")&&seen.count("version")&&seen.count("architecture")&&seen.count("maintainer")&&seen.count("description");
}
bool safePackageControl(const Path& file,const Path& control,const Path& log){std::error_code ec;if(!preflightNativeTar(file,true,controlLayout())||!std::filesystem::create_directory(control,ec)||run({"/usr/bin/dpkg-deb","-e",file.string(),control.string()},log,15)!=0)return false;bool seen=false;for(std::filesystem::directory_iterator it(control,ec),end;!ec&&it!=end;it.increment(ec)){auto name=it->path().filename().string();struct stat st{};if((name!="control"&&name!="md5sums")||lstat(it->path().c_str(),&st)||!S_ISREG(st.st_mode)||st.st_nlink!=1||st.st_uid!=geteuid()||(st.st_mode&07777)!=0644||st.st_size<=0)return false;if(name=="control")seen=true;}if(ec||!seen)return false;auto metadata=read(control/"control",65536);return metadata&&safeControlFields(*metadata);}
bool extractPackage(const Path& file,const Path& root,const Path& log){std::error_code ec;return preflightNativeTar(file,false,payloadArchiveLayout())&&std::filesystem::create_directory(root,ec)&&run({"/usr/bin/dpkg-deb","-x",file.string(),root.string()},log,30)==0&&nativeCandidateLayout(root);}
bool identityMatches(const Path& file,const Path& w,const std::string& version){return preflightNativeTar(file,true,controlLayout())&&run({"/usr/bin/dpkg-deb","-f",file.string(),"Package","Version","Architecture"},w/"recovery-identity",10)==0&&read(w/"recovery-identity",1024)==std::optional<std::string>("Package: syspulse-native-preview\nVersion: "+version+"\nArchitecture: amd64\n");}
bool installedFilesMatch(const Path& expected){for(const auto name:criticalFiles)if(!secureInstalledKey(Path("/")/name))return false;return nativeFullPayloadMatches("/",expected);}
}

// Operator-side, offline pre-signing admission. Exact bytes are copied to a private
// directory; no installed state, trust decision, execution or elevation is involved.
int verifyNativePackageArtifact(const Path& deb,const std::string& expected,const std::string& expectedDigest){
    if(!getuid()||getuid()!=geteuid()||getgid()!=getegid()||!nativeVersion(expected)||!hex64(expectedDigest))return 2;
    auto refuse=[](const char* message){std::cerr<<message<<"\n";return 4;};
    Work w;if(w.path.empty())return 3;
    constexpr std::size_t limit=64u*1024u*1024u;
    auto bytes=read(deb,limit);const auto local=w.path/"artifact.deb";
    if(!bytes||bytes->empty()||sha(*bytes)!=expectedDigest||!write(local,*bytes))return refuse("Package bytes differ from the reviewed SHA256 or are unavailable.");
    UpdateCheck reviewed;reviewed.authenticated=reviewed.newer=true;reviewed.digest=expectedDigest;reviewed.bytes=bytes->size();bytes.reset();
    if(!nativePayloadMatches(reviewed,local))return refuse("Reviewed package copy failed digest/size validation.");
    if(!identityMatches(local,w.path,expected))return refuse("Package control archive or package identity invalid.");
    if(!safePackageControl(local,w.path/"control",w.path/"control-log"))return refuse("Package control extraction, ownership, mode or field policy invalid.");
    if(!preflightNativeTar(local,false,payloadArchiveLayout()))return refuse("Package payload archive format or member policy invalid.");
    std::error_code ec;const auto payload=w.path/"payload";
    if(!std::filesystem::create_directory(payload,ec)||run({"/usr/bin/dpkg-deb","-x",local.string(),payload.string()},w.path/"extract-log",30)!=0)return refuse("Package payload extraction failed.");
    if(!nativeCandidateLayout(payload)||((*nativeVersion(expected))[3]>=163&&!hasSetup(payload)))return refuse("Extracted payload layout, required setup pair, permissions or pinned public key invalid.");
    std::cout<<"Offline package admission passed: "<<expected<<"\nSHA256: "<<expectedDigest<<"\nNo authenticity, installation or release authorization implied.\n";return 0;
}

int verifyInstalledRecoveryArtifact(const Path& deb,const std::string& expected,const std::string& expectedDigest){
    if(!getuid()||getuid()!=geteuid()||getgid()!=getegid()||!nativeVersion(expected)||!hex64(expectedDigest))return 2;
    auto refuse=[](const char* message){std::cerr<<message<<"\n";return 4;};
    Work w;if(w.path.empty())return 3;
    if(installedVersion(w.path)!=std::optional<std::string>(expected))return refuse("Installed native version differs from reviewed recovery package.");
    auto bytes=read(deb,64u*1024u*1024u);const auto local=w.path/"recovery.deb";
    if(!bytes||bytes->empty()||sha(*bytes)!=expectedDigest||!write(local,*bytes))return refuse("Recovery archive digest mismatch or unavailable.");
    UpdateCheck reviewed;reviewed.authenticated=reviewed.newer=true;reviewed.digest=expectedDigest;reviewed.bytes=bytes->size();bytes.reset();
    if(!nativePayloadMatches(reviewed,local)||!identityMatches(local,w.path,expected)||!safePackageControl(local,w.path/"control",w.path/"control-log")||!extractPackage(local,w.path/"payload",w.path/"extract-log"))return refuse("Recovery archive failed package admission.");
    if(!nativeFullPayloadMatches("/",w.path/"payload",0)||installedVersion(w.path)!=std::optional<std::string>(expected))return refuse("Recovery archive does not match complete root-owned installed payload.");
    std::cout<<"Exact installed recovery payload verified: "<<expected<<"\nSHA256: "<<expectedDigest<<"\nRead-only check; supplied digest is not signature or restore authorization.\n";return 0;
}

int verifyLegacyBootstrap(const Path& snapshot,const Path& deb,const std::string& expected,const std::string& expectedDigest){
    // Source/operator verification only. This route is never exposed by the privileged broker.
    if(!getuid()||getuid()!=geteuid()||getgid()!=getegid()||!nativeVersion(expected)||!hex64(expectedDigest))return 2;
    auto refuse=[](const char* message){std::cerr<<message<<"\n";return 4;};
    constexpr char legacyKey[]="/usr/share/syspulse/update-keys/alpha.gpg";
    if(!secureInstalledKey(legacyKey))return refuse("Legacy package-managed trust anchor unavailable or unsafe; no automatic bootstrap.");
    const auto key=read(legacyKey,65536);if(!key||!alphaKeyMatches(*key))return refuse("Legacy public anchor does not match the independent native owner pin.");
    Work w;if(w.path.empty())return 3;
    if(run({"/usr/bin/dpkg-query","-W","-f=${db:Status-Status} ${Architecture}","syspulse"},w.path/"legacy-status",5)!=0||read(w.path/"legacy-status",256)!=std::optional<std::string>("installed amd64"))return refuse("Supported installed legacy package unavailable.");
    if(run({"/usr/bin/dpkg-query","-S",legacyKey},w.path/"legacy-owner",5)!=0)return refuse("Legacy anchor package ownership could not be verified.");
    auto owner=read(w.path/"legacy-owner",1024);if(!owner||(*owner!=std::string("syspulse: ")+legacyKey+"\n"&&*owner!=std::string("syspulse:amd64: ")+legacyKey+"\n"))return refuse("Legacy anchor is not owned by the expected installed package.");
    const auto candidate=verifyNativeBootstrapSnapshot(legacyKey,snapshot/"InRelease",snapshot/"Packages",expected,std::time(nullptr));
    if(!candidate.authenticated||!candidate.newer||!candidate.token.empty()||candidate.version!=expected||candidate.digest!=expectedDigest)return refuse("Reviewed bootstrap candidate is not authenticated by current signed metadata.");
    const auto bytes=read(deb,candidate.bytes);const auto local=w.path/"candidate.deb";
    if(!bytes||bytes->size()!=candidate.bytes||sha(*bytes)!=expectedDigest||!write(local,*bytes)||!nativePayloadMatches(candidate,local))return refuse("Bootstrap package digest or size differs.");
    if(!identityMatches(local,w.path,expected)||!safePackageControl(local,w.path/"control",w.path/"control-log")||!extractPackage(local,w.path/"payload",w.path/"extract-log"))return refuse("Bootstrap package identity, control files or full payload layout invalid.");
    std::cout<<"Authenticated legacy-to-native bootstrap candidate: "<<expected<<"\nSHA256: "<<expectedDigest<<"\nNo installation, trust changes or legacy removal performed. Desktop acceptance and separate operator review still required.\n";return 0;
}

int installNativeUpdate(std::string_view token){
    // Root-side independent trust decision. Never accept a GUI-supplied URL/path/key.
    if(getuid()!=0||geteuid()!=0||!hex64(token))return 2;
    Work w;if(w.path.empty())return 3;
    auto refuse=[](const char* message){std::cerr<<message<<"\n";return 4;};
    UpdateLock lock;if(!lock.acquire())return refuse("Another native update is active or the update lock is unsafe. No changes made.");
    if(!trustedStateParent()||!ensureJournalDirectory(journalHome,0))return refuse("Unsafe persistent transaction storage.");
    const auto history=readUpdateJournal(journalHome,0);
    if(history.status==JournalStatus::Unsafe||(history.status==JournalStatus::Valid&&journalUncertain(history.record)))return refuse("Previous update outcome uncertain. Run administrator recovery status; no new mutation permitted.");
    if(!packageHealthy(w.path))return refuse("Package database requires attention; no update attempted.");
    auto old=installedVersion(w.path);if(!old)return refuse("Installed native package unavailable.");
    auto r=retrieve(w.path,*old);if(!r.authenticated||!r.newer||r.token!=token)return refuse("Reviewed update changed or cannot be authenticated. No changes made.");
    const auto space=256ull*1024*1024+8ull*(r.bytes+r.previousBytes);
    if(!diskReady(w.path,space)||!diskReady("/var/lib",space)||!diskReady("/usr",space))return refuse("Insufficient writable storage for update and recovery.");
    auto deb=w.path/"update.deb";
    if(!fetch(deb,r.filename,r.bytes)||!nativePayloadMatches(r,deb))return refuse("Downloaded package digest or size mismatch. No changes made.");
    if(!preflightNativeTar(deb,true,controlLayout())||run({"/usr/bin/dpkg-deb","-f",deb.string(),"Package","Version","Architecture"},w.path/"identity",10)!=0)return refuse("Package identity unavailable.");
    auto identity=read(w.path/"identity",1024);if(!identity||*identity!="Package: syspulse-native-preview\nVersion: "+r.version+"\nArchitecture: amd64\n")return refuse("Package identity mismatch.");
    if(!safePackageControl(deb,w.path/"candidate-control",w.path/"candidate-control-log"))return refuse("Unexpected package control files or maintainer scripts. No changes made.");
    const auto candidateRoot=w.path/"candidate-root";
    if(!extractPackage(deb,candidateRoot,w.path/"candidate-extract-log"))return refuse("Cannot inspect authenticated candidate package.");
    if(!nativeCandidateLayout(candidateRoot))return refuse("Candidate critical files or pinned key invalid. No changes made.");
    const auto previous=w.path/"previous.deb";
    UpdateCheck recovery=r;recovery.digest=r.previousDigest;recovery.bytes=r.previousBytes;
    if(!fetch(previous,r.previousFilename,r.previousBytes)||!nativePayloadMatches(recovery,previous))return refuse("Signed previous-version recovery package unavailable or invalid. No changes made.");
    if(!preflightNativeTar(previous,true,controlLayout())||run({"/usr/bin/dpkg-deb","-f",previous.string(),"Package","Version","Architecture"},w.path/"previous-identity",10)!=0)return refuse("Recovery package identity unavailable.");
    auto priorIdentity=read(w.path/"previous-identity",1024);if(!priorIdentity||*priorIdentity!="Package: syspulse-native-preview\nVersion: "+*old+"\nArchitecture: amd64\n")return refuse("Recovery package identity mismatch.");
    // Version alone cannot identify the exact installed recovery baseline.
    if(!safePackageControl(previous,w.path/"prior-control",w.path/"prior-control-log"))return refuse("Unexpected recovery control files or maintainer scripts.");
    const auto priorRoot=w.path/"prior-root";
    if(!extractPackage(previous,priorRoot,w.path/"extract-log"))return refuse("Cannot inspect authenticated recovery package.");
    for(const auto name:criticalFiles)if(!secureInstalledKey(Path("/")/name))return refuse("Installed critical file ownership or permissions unsafe.");
    if(!nativeCandidateLayout(priorRoot)||!installedFilesMatch(priorRoot))return refuse("Signed recovery archive differs from the full installed preview payload. No changes made.");
    // Simulate with no network or removals; refuse any additional package changes.
    if(run({"/usr/bin/apt-get","-s","--no-download","--no-remove","install",deb.string()},w.path/"plan",30)!=0)return refuse("Update dependency simulation failed.");
    auto plan=read(w.path/"plan",65536);if(!plan||!nativeUpdatePlanMatches(*plan,r.version,false,*old))return refuse("Update would change other packages or plan is incomplete.");
    const auto fresh=retrieve(w.path,*old);
    if(!fresh.authenticated||!fresh.newer||fresh.token!=token||installedVersion(w.path)!=old||!nativePayloadMatches(r,deb))return refuse("Signed metadata, installed version or update bytes changed. Review again.");
    UpdateJournal journal{"installing",*old,r.version,r.token,fresh.releaseDigest,r.digest,"syspulse-native-recovery-000000",fresh.issued,std::time(nullptr)};
    if(history.status==JournalStatus::Valid&&!updateJournalAllows(history.record,journal))return refuse("Signed metadata or candidate violates the persistent update high-water mark.");
    // dpkg only installs this verified archive, not the dependency solver's other packages.
    // No forced downgrade, dependency override, automatic retry, or automatic rollback.
    // Retain the authenticated prior archive before any mutation. Directory is
    // created under root-owned /var/lib; never follow a user-controlled path.
    struct stat st{};if(lstat("/var/lib",&st)||!S_ISDIR(st.st_mode)||st.st_uid!=0||(st.st_mode&0022))return refuse("Unsafe recovery storage parent.");
    char recoveryDir[]="/var/lib/syspulse-native-recovery-XXXXXX";if(!mkdtemp(recoveryDir))return refuse("Cannot reserve recovery storage.");
    const Path retained=Path(recoveryDir)/"previous.deb";
    std::error_code ec;if(!std::filesystem::copy_file(previous,retained,std::filesystem::copy_options::none,ec)||!nativePayloadMatches(recovery,retained)){std::filesystem::remove_all(recoveryDir,ec);return refuse("Cannot retain verified recovery package.");}
    const int fd=open(retained.c_str(),O_RDONLY|O_NOFOLLOW|O_CLOEXEC);if(fd<0||fsync(fd)){if(fd>=0)close(fd);std::filesystem::remove_all(recoveryDir,ec);return refuse("Cannot persist recovery package.");}close(fd);
    if(!durableCopy(deb,Path(recoveryDir)/"candidate.deb")||!nativePayloadMatches(r,Path(recoveryDir)/"candidate.deb")){std::filesystem::remove_all(recoveryDir,ec);return refuse("Cannot retain authenticated candidate package.");}
    for(auto name:{"InRelease","Packages"}){const auto target=Path(recoveryDir)/name;if(!std::filesystem::copy_file(w.path/name,target,std::filesystem::copy_options::none,ec)){std::filesystem::remove_all(recoveryDir,ec);return refuse("Cannot retain recovery signature evidence.");}const int evidence=open(target.c_str(),O_RDONLY|O_NOFOLLOW|O_CLOEXEC);if(evidence<0||fsync(evidence)){if(evidence>=0)close(evidence);std::filesystem::remove_all(recoveryDir,ec);return refuse("Cannot persist recovery signature evidence.");}close(evidence);}
    const int directory=open(recoveryDir,O_RDONLY|O_DIRECTORY|O_CLOEXEC),parent=open("/var/lib",O_RDONLY|O_DIRECTORY|O_CLOEXEC);const bool durable=directory>=0&&parent>=0&&fsync(directory)==0&&fsync(parent)==0;if(directory>=0)close(directory);if(parent>=0)close(parent);if(!durable){std::filesystem::remove_all(recoveryDir,ec);return refuse("Cannot persist recovery directory.");}
    std::cout<<"Verified prior package retained for explicit administrator recovery: "<<retained.string()<<"\n"<<std::flush;
    std::cout<<"Installing authenticated native update "<<r.version<<". Do not interrupt.\n"<<std::flush;
    if(!adminTrustedExecutable("/usr/bin/dpkg"))return 3;
    if(installedVersion(w.path)!=old||!installedFilesMatch(priorRoot))return refuse("Installed baseline changed after recovery preparation. Review again.");
    SystemSnapshotGuard snapshot;if(!snapshot.create("native-update"))return refuse("Mandatory system restore point unavailable; no update installed.");
    std::cout<<snapshot.receipt<<"\n"<<std::flush;
    if(installedVersion(w.path)!=old||!installedFilesMatch(priorRoot)||!nativeRetainedUpdateMatches(fresh,keyPath,Path(recoveryDir)/"InRelease",Path(recoveryDir)/"Packages",retained,Path(recoveryDir)/"candidate.deb",*old,std::time(nullptr)))return refuse("Installed state, retained archives or signed metadata changed or expired after backup. No update attempted.");
    journal.archive=Path(recoveryDir).filename().string();
    if(!packageHealthy(w.path)||!snapshot.beginMutation()||!writePhase(recoveryDir,journal))return refuse("Cannot persist pre-mutation transaction journal. No update attempted.");
    if(!packageMutation(Path(recoveryDir)/"candidate.deb",false,lock.fd)||installedVersion(w.path)!=std::optional<std::string>(r.version)||!packageHealthy(w.path)||!installedFilesMatch(candidateRoot)){
        std::cerr<<"Update outcome not verified. Inspect dpkg state; no automatic retry or rollback.\n";return 5;}
    journal.phase="installed";if(!writePhase(recoveryDir,journal)){std::cerr<<"Installed files verified, but journal completion failed; administrator inspection required.\n";return 5;}
    if(!snapshot.finishMutation(true))return refuse("Update verified but critical recovery hold could not be closed.");
    std::cout<<"Installed version and complete authenticated preview payload verified. Close and restart SysPulse.\n";return 0;
}
int nativeRecoveryStatus(){
    if(getuid()!=0||geteuid()!=0||!trustedStateParent())return 2;
    struct stat st{};if(lstat(journalHome.c_str(),&st)&&errno==ENOENT){std::cout<<"No R17 transaction journal.\n";return 0;}
    auto j=readUpdateJournal(journalHome,0);if(j.status==JournalStatus::Missing){std::cout<<"No recorded transaction.\n";return 0;}if(j.status!=JournalStatus::Valid){std::cerr<<"Unsafe transaction journal.\n";return 4;}
    std::cout<<"Phase: "<<j.record.phase<<"\nPrevious: "<<j.record.previous<<"\nCandidate: "<<j.record.candidate<<"\nArchive: /var/lib/"<<j.record.archive<<"\nReview token: "<<j.record.token<<"\n";
    if(journalUncertain(j.record))std::cout<<"Uncertain transaction: inspect dpkg and archive manually; no automatic mutation.\n";
    return 0;
}
int recoverNativeUpdate(std::string_view token){
    if(getuid()!=0||geteuid()!=0||!hex64(token)||!trustedStateParent())return 2;
    auto refuse=[](const char* m){std::cerr<<m<<"\n";return 4;};
    UpdateLock lock;if(!lock.acquire())return refuse("Update lock unavailable.");
    auto state=readUpdateJournal(journalHome,0);if(state.status!=JournalStatus::Valid||state.record.phase!="installed"||state.record.token!=token)return refuse("No verified completed transaction matching this explicit recovery approval.");
    auto j=state.record;const auto archive=Path("/var/lib")/j.archive;if(!safeArchive(archive)||!secureInstalledKey(keyPath))return refuse("Unsafe recovery archive or pinned key.");
    Work w;if(w.path.empty()||!packageHealthy(w.path)||installedVersion(w.path)!=std::optional<std::string>(j.candidate))return refuse("Package state is not a clean installed candidate. Manual investigation required.");
    // Historical evidence is evaluated at its recorded acceptance time, never for a new update.
    auto r=verifyNativeSnapshot(keyPath,archive/"InRelease",archive/"Packages",j.previous,j.accepted);
    if(!r.authenticated||!r.newer||r.token!=j.token||r.releaseDigest!=j.releaseDigest||r.issued!=j.issued||r.digest!=j.candidateDigest||r.version!=j.candidate)return refuse("Historical signed recovery evidence does not match the journal.");
    auto prior=r;prior.digest=r.previousDigest;prior.bytes=r.previousBytes;
    const auto previous=archive/"previous.deb",candidate=archive/"candidate.deb";
    if(!nativePayloadMatches(prior,previous)||!nativePayloadMatches(r,candidate)||!identityMatches(previous,w.path,j.previous)||!identityMatches(candidate,w.path,j.candidate))return refuse("Retained packages failed authentication.");
    if(!safePackageControl(previous,w.path/"old-control",w.path/"old-control-log")||!safePackageControl(candidate,w.path/"new-control",w.path/"new-control-log"))return refuse("Unexpected retained package control files.");
    const auto oldRoot=w.path/"old",newRoot=w.path/"new";
    if(!extractPackage(previous,oldRoot,w.path/"extract-old")||!extractPackage(candidate,newRoot,w.path/"extract-new")||!installedFilesMatch(newRoot))return refuse("Installed candidate or recovery package layout differs.");
    const auto space=256ull*1024*1024+8ull*(r.bytes+r.previousBytes);if(!diskReady(w.path,space)||!diskReady("/usr",space)||!diskReady("/var/lib",space))return refuse("Insufficient writable recovery storage.");
    if(run({"/usr/bin/apt-get","-s","--no-download","--no-remove","--allow-downgrades","install",previous.string()},w.path/"recovery-plan",30)!=0)return refuse("Recovery dependency simulation failed.");
    auto plan=read(w.path/"recovery-plan",65536);if(!plan||!nativeUpdatePlanMatches(*plan,j.previous,true,j.candidate)||!packageHealthy(w.path)||installedVersion(w.path)!=std::optional<std::string>(j.candidate)||!installedFilesMatch(newRoot))return refuse("Recovery would change other packages or state changed.");
    SystemSnapshotGuard snapshot;if(!snapshot.create("native-rollback"))return refuse("Mandatory system restore point unavailable; no rollback attempted.");
    std::cout<<snapshot.receipt<<"\n"<<std::flush;
    if(!packageHealthy(w.path)||installedVersion(w.path)!=std::optional<std::string>(j.candidate)||!installedFilesMatch(newRoot)||!nativeRetainedUpdateMatches(r,keyPath,archive/"InRelease",archive/"Packages",previous,candidate,j.previous,j.accepted))return refuse("Installed state or retained recovery evidence changed after backup.");
    j.phase="recovering";if(!snapshot.beginMutation()||!writePhase(archive,j))return refuse("Cannot persist recovery intent.");
    if(!packageMutation(previous,true,lock.fd)||installedVersion(w.path)!=std::optional<std::string>(j.previous)||!packageHealthy(w.path)||!installedFilesMatch(oldRoot)){std::cerr<<"Recovery uncertain. No automatic retry.\n";return 5;}
    j.phase="recovered";if(!writePhase(archive,j))return 5;
    if(!snapshot.finishMutation(true))return refuse("Rollback verified but critical recovery hold could not be closed.");
    std::cout<<"Authenticated previous version restored; restart SysPulse.\n";return 0;
}

int reconcileNativeUpdate(std::string_view token){
    if(getuid()!=0||geteuid()!=0||!hex64(token)||!trustedStateParent())return 2;
    auto refuse=[](const char* m){std::cerr<<m<<"\n";return 4;};
    UpdateLock lock;if(!lock.acquire())return refuse("Update lock unavailable.");
    auto state=readUpdateJournal(journalHome,0);if(state.status!=JournalStatus::Valid||!journalUncertain(state.record)||state.record.token!=token)return refuse("No matching uncertain transaction to reconcile.");
    auto j=state.record;const auto archive=Path("/var/lib")/j.archive;
    if(!safeArchive(archive)||!secureInstalledKey(keyPath))return refuse("Unsafe recovery archive or pinned key.");
    Work w;if(w.path.empty()||!packageHealthy(w.path))return refuse("Package database not clean. No package or journal changes made.");
    auto current=installedVersion(w.path);if(!current||(*current!=j.previous&&*current!=j.candidate))return refuse("Installed version is not a recorded baseline.");
    auto r=verifyNativeSnapshot(keyPath,archive/"InRelease",archive/"Packages",j.previous,j.accepted);
    if(!r.authenticated||!r.newer||r.token!=j.token||r.releaseDigest!=j.releaseDigest||r.issued!=j.issued||r.digest!=j.candidateDigest||r.version!=j.candidate)return refuse("Historical signed evidence does not match the journal.");
    auto prior=r;prior.digest=r.previousDigest;prior.bytes=r.previousBytes;
    auto previous=archive/"previous.deb",candidate=archive/"candidate.deb";
    if(!nativePayloadMatches(prior,previous)||!nativePayloadMatches(r,candidate)||!identityMatches(previous,w.path,j.previous)||!identityMatches(candidate,w.path,j.candidate))return refuse("Retained packages failed authentication.");
    auto expected=w.path/"expected";if(!extractPackage(*current==j.previous?previous:candidate,expected,w.path/"extract")||!installedFilesMatch(expected)||!packageHealthy(w.path)||installedVersion(w.path)!=current)return refuse("Installed files not a verified baseline. Manual recovery required.");
    j.phase=*current==j.previous?"recovered":"installed";
    if(!writePhase(archive,j))return refuse("Cannot persist reconciled state.");
    std::cout<<"Reconciled exact installed baseline; no package mutation performed.\n";return 0;
}

}
