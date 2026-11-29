// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/update_check.hpp"
#include "syspulse/native/update_policy.hpp"
#include "syspulse/native/admin_session.hpp"
#include <array>
#include <algorithm>
#include <charconv>
#include <chrono>
#include <fstream>
#include <iostream>
#include <set>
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
std::optional<std::string> read(const Path& p,std::size_t limit){std::ifstream in(p,std::ios::binary);if(!in)return {};std::string data;std::array<char,4096> b{};while(in){in.read(b.data(),b.size());auto n=static_cast<std::size_t>(in.gcount());if(n>limit-data.size())return {};data.append(b.data(),n);}if(in.bad())return {};return data;}
bool write(const Path& p,std::string_view bytes){std::ofstream f(p,std::ios::binary|std::ios::trunc);f.write(bytes.data(),static_cast<std::streamsize>(bytes.size()));return static_cast<bool>(f);}
int run(std::vector<std::string> args,const Path& output,int timeout){
    if(args.empty()||!adminTrustedExecutable(args.front()))return -1;
    std::vector<char*> argv;for(auto& a:args)argv.push_back(a.data());argv.push_back(nullptr);
    char path[]="PATH=/usr/bin:/usr/sbin:/bin:/sbin",lang[]="LC_ALL=C",home[]="HOME=/nonexistent";char* env[]={path,lang,home,nullptr};
    posix_spawn_file_actions_t a;int rc=posix_spawn_file_actions_init(&a);if(rc)return -1;
    if(!rc)rc=posix_spawn_file_actions_addopen(&a,0,"/dev/null",O_RDONLY,0);
    if(!rc)rc=posix_spawn_file_actions_addopen(&a,1,output.c_str(),O_WRONLY|O_CREAT|O_TRUNC,0600);
    if(!rc)rc=posix_spawn_file_actions_addopen(&a,2,"/dev/null",O_WRONLY,0);
    if(!rc)rc=posix_spawn_file_actions_addclosefrom_np(&a,3);
    pid_t pid=-1;if(!rc)rc=posix_spawn(&pid,argv[0],&a,nullptr,argv.data(),env);posix_spawn_file_actions_destroy(&a);if(rc)return -1;
    const auto end=std::chrono::steady_clock::now()+std::chrono::seconds(timeout);int status{};
    for(;;){auto n=waitpid(pid,&status,WNOHANG);if(n==pid)return WIFEXITED(status)?WEXITSTATUS(status):-1;if(n<0&&errno!=EINTR)return -1;if(std::chrono::steady_clock::now()>=end){kill(pid,SIGKILL);while(waitpid(pid,&status,0)<0&&errno==EINTR){}return -1;}std::this_thread::sleep_for(std::chrono::milliseconds(25));}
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
UpdateCheck inspect(const std::string& release,const std::string& index,const std::string& installed,std::time_t now){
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
        if(entry["Architecture"]!="amd64"||!hex64(entry["SHA256"])||!nativeVersion(entry["Version"])||entry["Filename"].rfind("pool/",0)!=0||entry["Filename"].find("..")!=std::string::npos||entry["Filename"].find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_./+~-")!=std::string::npos){malformed=true;return;}
        auto v=nativeVersion(entry["Version"]);std::size_t size=0;const auto& raw=entry["Size"];auto parsed=std::from_chars(raw.data(),raw.data()+raw.size(),size);
        if(!seen.insert(*v).second||parsed.ec!=std::errc{}||parsed.ptr!=raw.data()+raw.size()||size==0||size>64u*1024u*1024u||entry["Filename"].size()>200||entry["Filename"].size()<4||entry["Filename"].substr(entry["Filename"].size()-4)!=".deb"){malformed=true;return;}
        if(*v==*current){previousFilename=entry["Filename"];previousDigest=entry["SHA256"];previousBytes=size;}
        if(!best||*best<*v){best=v;version=entry["Version"];filename=entry["Filename"];packageDigest=entry["SHA256"];packageBytes=size;}}
        entry.clear();};
    while(std::getline(in,line)){if(line.empty()){finish();continue;}if(line.front()==' '||line.front()=='\t')continue;auto p=line.find(": ");if(p==line.npos||!entry.emplace(line.substr(0,p),line.substr(p+2)).second)return failure("Malformed signed package index.",true);}finish();
    if(malformed)return failure("Invalid or ambiguous native package entry.",true);
    if(!best)return failure("Authenticated feed contains no matching native amd64 package. Legacy packages are refused.",true);
    if(*best<=*current)return {true,false,version,"No newer native version in authenticated feed.",{},{},{},0,{},{},0};
    if(!previousBytes)return {true,false,version,"Newer native version exists, but the signed recovery package for the installed version is missing. Installation refused.",{},{},{},0,{},{},0};
    const auto token=sha(installed+"\n"+version+"\n"+filename+"\n"+packageDigest+"\n"+std::to_string(packageBytes)+"\n"+previousFilename+"\n"+previousDigest+"\n"+std::to_string(previousBytes));
    return {true,true,version,"Authenticated native update available. Review before installing.",token,filename,packageDigest,packageBytes,previousFilename,previousDigest,previousBytes};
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
UpdateCheck verifyNativeSnapshot(const Path& key,const Path& inrelease,const Path& packages,const std::string& installed,std::time_t now){
    auto k=read(key,65536),r=read(inrelease,maxMetadata),p=read(packages,maxMetadata);if(!k||!r||!p||!snapshotKeyMatches(*k))return failure("Missing or incorrect pinned update key or metadata.");
    Work work;if(work.path.empty()||!write(work.path/"key.gpg",*k)||!write(work.path/"InRelease",*r))return failure("Cannot create private verification workspace.");
    if(run({"/usr/bin/gpgv","--homedir",work.path.string(),"--keyring",(work.path/"key.gpg").string(),"--output",(work.path/"Release").string(),(work.path/"InRelease").string()},"/dev/null",15)!=0)return failure("Signed metadata authentication failed.");
    auto verified=read(work.path/"Release",maxMetadata);if(!verified)return failure("Authenticated release unavailable.");return inspect(*verified,*p,installed,now);
}
namespace {
std::optional<std::string> installedVersion(const Path& work){
    if(run({"/usr/bin/dpkg-query","-W","-f=${db:Status-Status} ${Version} ${Architecture}","syspulse-native-preview"},work/"installed",5)!=0)return {};
    auto data=read(work/"installed",256);std::string status,version,arch,extra;std::istringstream input(data?*data:"");if(!(input>>status>>version>>arch)||(input>>extra)||status!="installed"||arch!="amd64"||!nativeVersion(version))return {};return version;
}
bool fetch(const Path& target,const std::string& name,std::size_t limit){return run({"/usr/bin/curl","--disable","--fail","--silent","--show-error","--proto","=https","--tlsv1.2","--max-time","30","--max-filesize",std::to_string(limit),"--output",target.string(),std::string(feed)+name},"/dev/null",35)==0;}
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
bool nativeUpdatePlanMatches(std::string_view output,std::string_view version){
    if(!nativeVersion(version)||output.size()>65536)return false;
    std::istringstream in{std::string(output)};std::string line;unsigned inst=0,conf=0,summary=0;
    while(std::getline(in,line)){
        if(line.rfind("Remv ",0)==0||line.rfind("Purg ",0)==0)return false;
        if(line.rfind("Inst ",0)==0||line.rfind("Conf ",0)==0){std::istringstream row(line);std::string op,pkg;row>>op>>pkg;if(pkg!="syspulse-native-preview"&&pkg!="syspulse-native-preview:amd64")return false;const auto marker="("+std::string(version)+" ";if(line.find(marker)==line.npos)return false;if(op=="Inst")++inst;else ++conf;}
        if(line.find(" upgraded, ")!=line.npos){if(line.rfind("1 upgraded, 0 newly installed, 0 to remove and ",0)!=0)return false;++summary;}
    }return inst==1&&conf==1&&summary==1;
}
int installNativeUpdate(std::string_view token){
    // Root-side independent trust decision. Never accept a GUI-supplied URL/path/key.
    if(getuid()!=0||geteuid()!=0||!hex64(token))return 2;
    Work w;if(w.path.empty())return 3;
    auto refuse=[](const char* message){std::cerr<<message<<"\n";return 4;};
    auto old=installedVersion(w.path);if(!old)return refuse("Installed native package unavailable.");
    auto r=retrieve(w.path,*old);if(!r.authenticated||!r.newer||r.token!=token)return refuse("Reviewed update changed or cannot be authenticated. No changes made.");
    auto deb=w.path/"update.deb";
    if(!fetch(deb,r.filename,r.bytes)||!nativePayloadMatches(r,deb))return refuse("Downloaded package digest or size mismatch. No changes made.");
    if(run({"/usr/bin/dpkg-deb","-f",deb.string(),"Package","Version","Architecture"},w.path/"identity",10)!=0)return refuse("Package identity unavailable.");
    auto identity=read(w.path/"identity",1024);if(!identity||*identity!="Package: syspulse-native-preview\nVersion: "+r.version+"\nArchitecture: amd64\n")return refuse("Package identity mismatch.");
    const auto previous=w.path/"previous.deb";
    UpdateCheck recovery=r;recovery.digest=r.previousDigest;recovery.bytes=r.previousBytes;
    if(!fetch(previous,r.previousFilename,r.previousBytes)||!nativePayloadMatches(recovery,previous))return refuse("Signed previous-version recovery package unavailable or invalid. No changes made.");
    if(run({"/usr/bin/dpkg-deb","-f",previous.string(),"Package","Version","Architecture"},w.path/"previous-identity",10)!=0)return refuse("Recovery package identity unavailable.");
    auto priorIdentity=read(w.path/"previous-identity",1024);if(!priorIdentity||*priorIdentity!="Package: syspulse-native-preview\nVersion: "+*old+"\nArchitecture: amd64\n")return refuse("Recovery package identity mismatch.");
    // Simulate with no network or removals; refuse any additional package changes.
    if(run({"/usr/bin/apt-get","-s","--no-download","--no-remove","install",deb.string()},w.path/"plan",30)!=0)return refuse("Update dependency simulation failed.");
    auto plan=read(w.path/"plan",65536);if(!plan||!nativeUpdatePlanMatches(*plan,r.version))return refuse("Update would change other packages or plan is incomplete.");
    const auto fresh=verifyNativeSnapshot(keyPath,w.path/"InRelease",w.path/"Packages",*old,std::time(nullptr));
    if(!fresh.authenticated||!fresh.newer||fresh.token!=token||installedVersion(w.path)!=old||!nativePayloadMatches(r,deb))return refuse("Signed metadata, installed version or update bytes changed. Review again.");
    // dpkg only installs this verified archive, not the dependency solver's other packages.
    // No forced downgrade, dependency override, automatic retry, or automatic rollback.
    // Retain the authenticated prior archive before any mutation. Directory is
    // created under root-owned /var/lib; never follow a user-controlled path.
    struct stat st{};if(lstat("/var/lib",&st)||!S_ISDIR(st.st_mode)||st.st_uid!=0||(st.st_mode&0022))return refuse("Unsafe recovery storage parent.");
    char recoveryDir[]="/var/lib/syspulse-native-recovery-XXXXXX";if(!mkdtemp(recoveryDir))return refuse("Cannot reserve recovery storage.");
    const Path retained=Path(recoveryDir)/"previous.deb";
    std::error_code ec;if(!std::filesystem::copy_file(previous,retained,std::filesystem::copy_options::none,ec)||!nativePayloadMatches(recovery,retained)){std::filesystem::remove_all(recoveryDir,ec);return refuse("Cannot retain verified recovery package.");}
    const int fd=open(retained.c_str(),O_RDONLY|O_NOFOLLOW|O_CLOEXEC);if(fd<0||fsync(fd)){if(fd>=0)close(fd);std::filesystem::remove_all(recoveryDir,ec);return refuse("Cannot persist recovery package.");}close(fd);
    for(auto name:{"InRelease","Packages"}){const auto target=Path(recoveryDir)/name;if(!std::filesystem::copy_file(w.path/name,target,std::filesystem::copy_options::none,ec)){std::filesystem::remove_all(recoveryDir,ec);return refuse("Cannot retain recovery signature evidence.");}const int evidence=open(target.c_str(),O_RDONLY|O_NOFOLLOW|O_CLOEXEC);if(evidence<0||fsync(evidence)){if(evidence>=0)close(evidence);std::filesystem::remove_all(recoveryDir,ec);return refuse("Cannot persist recovery signature evidence.");}close(evidence);}
    const int directory=open(recoveryDir,O_RDONLY|O_DIRECTORY|O_CLOEXEC),parent=open("/var/lib",O_RDONLY|O_DIRECTORY|O_CLOEXEC);const bool durable=directory>=0&&parent>=0&&fsync(directory)==0&&fsync(parent)==0;if(directory>=0)close(directory);if(parent>=0)close(parent);if(!durable){std::filesystem::remove_all(recoveryDir,ec);return refuse("Cannot persist recovery directory.");}
    std::cout<<"Verified prior package retained for explicit administrator recovery: "<<retained.string()<<"\n"<<std::flush;
    std::cout<<"Installing authenticated native update "<<r.version<<". Do not interrupt.\n"<<std::flush;
    if(!adminTrustedExecutable("/usr/bin/dpkg"))return 3;
    if(installedVersion(w.path)!=old)return refuse("Installed version changed after recovery preparation. Review again.");
    // No timeout/kill during package mutation. Preserve inherited output for the broker.
    const auto file=deb.string();pid_t child=fork();if(child<0)return 3;
    if(child==0){execl("/usr/bin/dpkg","dpkg","--no-force-downgrade","--install",file.c_str(),static_cast<char*>(nullptr));_exit(127);}
    int status{};pid_t waited;do{waited=waitpid(child,&status,0);}while(waited<0&&errno==EINTR);
    if(waited!=child||!WIFEXITED(status)||WEXITSTATUS(status)!=0||installedVersion(w.path)!=std::optional<std::string>(r.version)){std::cerr<<"Update outcome not verified. Inspect dpkg state; no automatic retry or rollback.\n";return 5;}
    std::cout<<"Installed version verified. Close and restart SysPulse.\n";return 0;
}
}
