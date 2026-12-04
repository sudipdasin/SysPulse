// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/initramfs_recovery.hpp"
#include "syspulse/native/recovery_evidence.hpp"
#include "syspulse/native/backup.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <fcntl.h>
#include <iostream>
#include <memory>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <sys/syscall.h>
#include <linux/fs.h>
#include <poll.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <openssl/evp.h>
#include <vector>
namespace syspulse::native {
namespace fs=std::filesystem;
namespace {
constexpr std::uint64_t cap=256ULL*1024*1024;
constexpr std::size_t outputCap=4*1024*1024;
struct Fd {int v;~Fd(){if(v>=0)close(v);} Fd(const Fd&)=delete;Fd& operator=(const Fd&)=delete;explicit Fd(int n):v(n){}};
bool ordinary(){return getuid()!=0&&getuid()==geteuid()&&getgid()==getegid();}
bool trusted(const char* path){struct stat st{};return lstat(path,&st)==0&&S_ISREG(st.st_mode)&&st.st_uid==0&&!(st.st_mode&0022)&&(st.st_mode&0111);}
bool privateDir(const std::string& p,struct stat& s){std::error_code ec;auto canonical=fs::canonical(p,ec);return !ec&&canonical.string()==p&&!lstat(p.c_str(),&s)&&S_ISDIR(s.st_mode)&&s.st_uid==getuid()&&(s.st_mode&0777)==0700;}
bool sameDir(const struct stat& a,const struct stat& b){return a.st_dev==b.st_dev&&a.st_ino==b.st_ino;}
bool unchanged(const std::string& path,const struct stat& old){struct stat now{};return lstat(path.c_str(),&now)==0&&sameDir(old,now)&&old.st_size==now.st_size&&old.st_mtim.tv_sec==now.st_mtim.tv_sec&&old.st_mtim.tv_nsec==now.st_mtim.tv_nsec&&old.st_ctim.tv_sec==now.st_ctim.tv_sec&&old.st_ctim.tv_nsec==now.st_ctim.tv_nsec;}
bool safeWorkspace(const std::string& p){if(p.empty()||p.size()>2048||p.front()!='/'||std::any_of(p.begin(),p.end(),[](unsigned char c){return c<32||c==127;}))return false;const auto name=fs::path(p).filename().string();if(name.rfind("SysPulse-boot-recovery-",0)!=0||name.size()<=23)return false;for(const std::string base:{"/boot","/efi","/etc","/usr","/lib","/lib64","/bin","/sbin","/dev","/proc","/sys","/run"})if(p==base||p.rfind(base+"/",0)==0)return false;return true;}
bool absent(const std::string& p){struct stat s{};return lstat(p.c_str(),&s)<0&&errno==ENOENT;}
struct Run {bool ok=false;std::string output;};
Run bounded(const char* exe,const std::vector<std::string>& args,const std::string& tmp,int seconds,const char* argv0=nullptr){
    Run r; if(!trusted(exe))return r;
    int p[2];if(pipe2(p,O_CLOEXEC))return r; Fd rd(p[0]),wr(p[1]);
    std::vector<char*> av{const_cast<char*>(argv0?argv0:exe)};for(const auto& a:args)av.push_back(const_cast<char*>(a.c_str()));av.push_back(nullptr);
    std::string tmpEnv="TMPDIR="+tmp;std::string homeEnv="HOME="+tmp;char* env[]={const_cast<char*>("PATH=/usr/sbin:/usr/bin:/sbin:/bin"),const_cast<char*>("LC_ALL=C"),tmpEnv.data(),homeEnv.data(),nullptr};
    const pid_t pid=fork();if(pid<0)return r;
    if(!pid){if(setpgid(0,0)||chdir(tmp.c_str()))_exit(126);umask(0077);struct rlimit size{cap,cap},cpu{static_cast<rlim_t>(seconds),static_cast<rlim_t>(seconds)},core{0,0};if(setrlimit(RLIMIT_FSIZE,&size)||setrlimit(RLIMIT_CPU,&cpu)||setrlimit(RLIMIT_CORE,&core))_exit(126);int null=open("/dev/null",O_RDONLY);if(null<0||dup2(null,STDIN_FILENO)<0||dup2(wr.v,STDOUT_FILENO)<0||dup2(wr.v,STDERR_FILENO)<0)_exit(126);close(null);execve(exe,av.data(),env);_exit(127);}
    setpgid(pid,pid);close(wr.v);wr.v=-1;int flags=fcntl(rd.v,F_GETFL);bool good=flags>=0&&fcntl(rd.v,F_SETFL,flags|O_NONBLOCK)==0;bool eof=false,done=false;int status=0;auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(seconds);std::array<char,8192> buf{};
    while(good&&std::chrono::steady_clock::now()<deadline){if(!eof){pollfd f{rd.v,POLLIN|POLLHUP,0};int n=poll(&f,1,50);if(n<0&&errno!=EINTR){good=false;break;}if(n>0){for(;;){auto count=read(rd.v,buf.data(),buf.size());if(count>0){if(static_cast<std::size_t>(count)>outputCap-r.output.size()){good=false;break;}r.output.append(buf.data(),static_cast<std::size_t>(count));}else if(count==0){eof=true;break;}else if(errno==EINTR)continue;else if(errno==EAGAIN)break;else{good=false;break;}}}}else usleep(10000);if(!done){auto w=waitpid(pid,&status,WNOHANG);if(w==pid)done=true;else if(w<0&&errno!=EINTR)good=false;}if(eof&&done)break;}
    if(!good||!eof||!done){kill(-pid,SIGKILL);if(!done)while(waitpid(pid,&status,0)<0&&errno==EINTR){}return r;}r.ok=WIFEXITED(status)&&WEXITSTATUS(status)==0;return r;
}
std::string digest(const std::string& p,uid_t owner=getuid()){Fd fd(open(p.c_str(),O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK));struct stat s{};if(fd.v<0||fstat(fd.v,&s)||!S_ISREG(s.st_mode)||s.st_uid!=owner||s.st_nlink!=1||s.st_size<=0||static_cast<std::uint64_t>(s.st_size)>cap)return {};auto ctx=std::unique_ptr<EVP_MD_CTX,decltype(&EVP_MD_CTX_free)>(EVP_MD_CTX_new(),EVP_MD_CTX_free);if(!ctx||EVP_DigestInit_ex(ctx.get(),EVP_sha256(),nullptr)!=1)return {};std::array<unsigned char,65536> buf{};std::uint64_t total=0;for(;;){auto n=read(fd.v,buf.data(),buf.size());if(n<0&&errno==EINTR)continue;if(n<0)return {};if(!n)break;total+=static_cast<unsigned>(n);if(total>cap||EVP_DigestUpdate(ctx.get(),buf.data(),static_cast<std::size_t>(n))!=1)return {};}unsigned char hash[EVP_MAX_MD_SIZE]{};unsigned len=0;if(total!=static_cast<std::uint64_t>(s.st_size)||EVP_DigestFinal_ex(ctx.get(),hash,&len)!=1||len!=32)return {};std::string result;for(unsigned i=0;i<len;i++){constexpr char hex[]="0123456789abcdef";result+=hex[hash[i]>>4];result+=hex[hash[i]&15];}return result;}
}
bool validInitramfsListing(std::string_view text,std::string_view release){if(!validKernelRelease(release)||text.empty()||text.size()>outputCap||text.back()!='\n'||text.find('\0')!=text.npos)return false;const std::string a="lib/modules/"+std::string(release)+"/modules.dep",b="usr/"+a;bool init=false,dep=false,local=false;unsigned count=0;while(!text.empty()){auto end=text.find('\n');if(end==text.npos)return false;auto row=text.substr(0,end);text.remove_prefix(end+1);if(row.empty()||row.size()>4096||++count>100000||row.front()=='/'||row.find("../")!=row.npos||row==".."||(row.size()>=3&&row.substr(row.size()-3)=="/..")||std::any_of(row.begin(),row.end(),[](unsigned char c){return c<32||c==127;}))return false;if(row.rfind("./",0)==0)row.remove_prefix(2);if(row.empty())return false;if(row=="init"){if(init)return false;init=true;}if(row==a||row==b){if(dep)return false;dep=true;}if(row=="scripts/local"){if(local)return false;local=true;}}return init&&dep&&local;}
int rebuildInitramfs(const std::string& release,const std::string& workspace,std::istream& in,std::ostream& out){
    auto reject=[&](const char* s){out<<"REFUSED: "<<s<<". No live boot files changed.\n";return 2;};
    if(!ordinary()||!validKernelRelease(release)||!safeWorkspace(workspace))return reject("ordinary account, valid installed release and private named recovery workspace required");
    struct stat dir{},module{},kernel{};std::error_code ec;const auto modules="/lib/modules/"+release,kernelPath="/boot/vmlinuz-"+release,dest=workspace+"/initrd.img-"+release;
    if(!privateDir(workspace,dir)||!absent(dest)||lstat(modules.c_str(),&module)||!S_ISDIR(module.st_mode)||module.st_uid!=0||(module.st_mode&0022)||lstat(kernelPath.c_str(),&kernel)||!S_ISREG(kernel.st_mode)||kernel.st_uid!=0||(kernel.st_mode&0022)||kernel.st_size<=0)return reject("unsafe workspace, existing output or missing stock installed kernel/modules");
    if(!trusted("/usr/sbin/mkinitramfs")||!trusted("/usr/bin/lsinitramfs")||!trusted("/usr/bin/unmkinitramfs"))return reject("trusted distribution initramfs tools unavailable");
    auto space=fs::space(workspace,ec);if(ec||space.available<2ULL*1024*1024*1024)return reject("at least 2 GiB of free recovery workspace is required");
    out<<"Rebuild initramfs for installed kernel "<<release<<" in "<<workspace<<". Runs distribution hooks as your ordinary account; never installs, modifies /boot or reboots. This is a recovery candidate, not bootability proof. Type REBUILD INITRAMFS: "<<std::flush;
    for(char c:std::string_view("REBUILD INITRAMFS\n"))if(in.get()!=c)return reject("not authorized");
    struct stat now{};if(!privateDir(workspace,now)||!sameDir(dir,now)||!absent(dest)||!unchanged(modules,module)||!unchanged(kernelPath,kernel))return reject("workspace or installed kernel changed after review");
    auto tmpl=workspace+"/.build-XXXXXX";if(!mkdtemp(tmpl.data()))return reject("cannot create isolated working directory");
    struct stat created{};if(!privateDir(tmpl,created))return reject("working directory identity unavailable");
    struct Cleanup {std::string path;struct stat expected;~Cleanup(){struct stat current{};if(privateDir(path,current)&&sameDir(expected,current)){std::error_code e;fs::remove_all(path,e);}}} clean{tmpl,created};const auto candidate=tmpl+"/candidate";
    auto build=bounded("/usr/sbin/mkinitramfs",{"-o",candidate,release},tmpl,180);if(!build.ok){out<<"Build failed or timed out; no recovery artifact published.\n";return 1;}
    auto hash=digest(candidate);if(hash.empty()){out<<"Invalid generated candidate; no publication.\n";return 1;}
    auto list=bounded("/usr/bin/lsinitramfs",{candidate},tmpl,45);if(!list.ok||!validInitramfsListing(list.output,release)||digest(candidate)!=hash){out<<"Archive structure or identity not verified; no publication.\n";return 1;}
    if(!privateDir(workspace,now)||!sameDir(dir,now)||!absent(dest)||!unchanged(modules,module)||!unchanged(kernelPath,kernel))return reject("workspace, output or installed kernel changed during build");
    BackupReview review;if(!review.prepareVerified(candidate,dest,hash))return reject("publication preflight failed");auto result=review.apply();if(!result.published||!result.durable||result.sha256!=hash){out<<"Publication not durably verified; inspect workspace; do not retry blindly.\n";return 1;}
    out<<"Rebuilt and structurally verified initramfs: "<<dest<<"\nSHA256: "<<hash<<"\nLive boot files unchanged by this operation. Offline integration and actual boot qualification remain required.\n";return 0;
}

namespace {
bool modulePath(std::string_view p){
    if(p.size()>512||p.rfind("kernel/",0)!=0||p.find("..")!=p.npos||p.find("//")!=p.npos)return false;
    if(!std::all_of(p.begin(),p.end(),[](unsigned char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='/'||c=='_'||c=='-'||c=='.'||c=='+';}))return false;
    for(auto suffix:{std::string_view(".ko"),std::string_view(".ko.xz"),std::string_view(".ko.zst"),std::string_view(".ko.gz")})if(p.size()>suffix.size()&&p.substr(p.size()-suffix.size())==suffix)return true;
    return false;
}
using Inventory=std::map<std::string,std::string>;
std::optional<Inventory> stockInventory(const std::string& base,const char** reason=nullptr){
    auto fail=[&](const char* message)->std::optional<Inventory>{if(reason)*reason=message;return {};};
    if(reason)*reason=nullptr;
    std::error_code ec;Inventory inv;std::uint64_t total=0;unsigned visited=0;
    auto record=[&](const fs::path& p,const std::string& key,bool directory){struct stat st{};if(lstat(p.c_str(),&st)||st.st_uid!=0||(st.st_mode&0022)||(directory?!S_ISDIR(st.st_mode):!S_ISREG(st.st_mode)))return false;
        if(directory){inv[key]=std::to_string(st.st_ino)+":"+std::to_string(st.st_ctim.tv_sec)+":"+std::to_string(st.st_ctim.tv_nsec);return true;}
        if(st.st_size<=0||static_cast<std::uint64_t>(st.st_size)>cap||total+static_cast<std::uint64_t>(st.st_size)>2ULL*1024*1024*1024)return false;
        total+=static_cast<std::uint64_t>(st.st_size);auto hash=digest(p.string(),0);if(hash.empty()||!unchanged(p.string(),st))return false;inv[key]=hash;return true;};
    if(!record(base,".",true)||!record(base+"/kernel","kernel",true))return fail("stock module directory missing or unsafe");
    // Only the distribution's stock module directory is supported. Never rebuild DKMS/extra trees here.
    for(fs::directory_iterator it(base,ec),end;!ec&&it!=end;it.increment(ec)){auto name=it->path().filename().string();if(name=="kernel")continue;if(name=="build"||name=="source"){if(!it->is_symlink(ec)||ec)return fail("unexpected build/source entry");continue;}if(name.rfind("modules.",0)!=0||!it->is_regular_file(ec)||it->is_symlink(ec)||ec)return fail("non-stock top-level module entry");}
    if(ec)return fail("module directory enumeration failed");
    for(const char* name:{"modules.order","modules.builtin","modules.builtin.modinfo"})if(!record(base+"/"+name,name,false))return fail("required stock metadata missing, unsafe or unreadable");
    for(fs::recursive_directory_iterator it(base+"/kernel",ec),end;!ec&&it!=end;it.increment(ec)){
        if(++visited>30000)return fail("module inventory exceeds entry limit");
        auto key=it->path().lexically_relative(base).generic_string();auto status=it->symlink_status(ec);if(ec)return fail("module status unavailable");
        if(fs::is_directory(status)){if(!record(it->path(),key,true))return fail("unsafe stock module subdirectory");}
        else if(!fs::is_regular_file(status)||!modulePath(key)||!record(it->path(),key,false))return fail("non-stock, unreadable, changing or oversized module file");
    }
    if(ec||visited==0)return fail("stock module tree empty or enumeration failed");
    return inv;
}
std::optional<std::string> smallFile(const std::string& path){Fd fd(open(path.c_str(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK));struct stat st{};if(fd.v<0||fstat(fd.v,&st)||!S_ISREG(st.st_mode)||st.st_uid!=getuid()||st.st_size<=0||st.st_size>static_cast<off_t>(outputCap))return {};std::string result;std::array<char,8192>b{};for(;;){auto n=read(fd.v,b.data(),b.size());if(n<0&&errno==EINTR)continue;if(n<0||result.size()+static_cast<size_t>(n)>outputCap)return {};if(!n)break;result.append(b.data(),static_cast<size_t>(n));}if(result.size()!=static_cast<size_t>(st.st_size))return {};return result;}
const std::set<std::string> requiredIndexes{"modules.alias","modules.alias.bin","modules.builtin.bin","modules.dep","modules.dep.bin","modules.softdep","modules.symbols","modules.symbols.bin"};
const std::set<std::string> optionalIndexes{"modules.builtin.alias.bin","modules.devname","modules.weakdep"};
std::optional<Inventory> indexes(const std::string& dir){std::error_code ec;Inventory hashes;for(fs::directory_iterator it(dir,ec),end;!ec&&it!=end;it.increment(ec)){auto name=it->path().filename().string();if(!requiredIndexes.count(name)&&!optionalIndexes.count(name))return {};struct stat st{};if(lstat(it->path().c_str(),&st)||!S_ISREG(st.st_mode)||st.st_uid!=getuid()||st.st_nlink!=1||(st.st_mode&0022)||st.st_size<0)return {};if(st.st_size==0){if(requiredIndexes.count(name)&&name!="modules.softdep"&&name!="modules.alias"&&name!="modules.symbols")return {};hashes[name]="e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855";}else{auto hash=digest(it->path().string());if(hash.empty())return {};hashes[name]=hash;}}
    if(ec)return {};
    for(const auto& name:requiredIndexes)if(!hashes.count(name))return {};
    return hashes;
}
}
bool validModuleDependencies(std::string_view raw,const std::set<std::string>& modules){
    if(modules.empty()||raw.empty()||raw.size()>outputCap||raw.back()!='\n'||raw.find('\0')!=raw.npos)return false;
    std::set<std::string> seen;std::map<std::string,std::vector<std::string>> reverse;std::map<std::string,std::size_t> counts;
    while(!raw.empty()){auto end=raw.find('\n');auto row=raw.substr(0,end);raw.remove_prefix(end+1);auto split=row.find(':');if(split==row.npos||row.size()>65536)return false;std::string key(row.substr(0,split));if(!modulePath(key)||!modules.count(key)||!seen.insert(key).second)return false;
        row.remove_prefix(split+1);std::set<std::string> deps;while(!row.empty()){if(row.front()!=' ')return false;row.remove_prefix(1);auto next=row.find(' ');std::string dep(row.substr(0,next));if(!modulePath(dep)||dep==key||!modules.count(dep)||!deps.insert(dep).second)return false;if(next==row.npos)break;row.remove_prefix(next);}
        counts[key]=deps.size();for(const auto& dep:deps)reverse[dep].push_back(key);}
    if(seen!=modules)return false;
    std::vector<std::string> ready;for(const auto& [name,count]:counts)if(!count)ready.push_back(name);std::size_t processed=0;
    while(!ready.empty()){auto name=std::move(ready.back());ready.pop_back();++processed;for(const auto& dependent:reverse[name])if(--counts[dependent]==0)ready.push_back(dependent);}
    return processed==modules.size();
}
int rebuildDriverIndexes(const std::string& release,const std::string& workspace,std::istream& in,std::ostream& out){
    auto refuse=[&](const char* msg){out<<"REFUSED: "<<msg<<". No live module indexes written.\n";return 2;};
    if(!ordinary()||!validKernelRelease(release)||!safeWorkspace(workspace))return refuse("ordinary account, valid installed release and private named recovery workspace required");
    const auto source="/lib/modules/"+release,leaf="driver-indexes-"+release,dest=workspace+"/"+leaf;
    struct stat dir{},now{};if(!privateDir(workspace,dir)||!absent(dest)||!trusted("/usr/bin/kmod"))return refuse("unsafe workspace, existing output or trusted kmod unavailable");
    std::error_code ec;auto space=fs::space(workspace,ec);if(ec||space.available<256ULL*1024*1024)return refuse("256 MiB free recovery workspace required");
    const char* inventoryReason=nullptr;auto before=stockInventory(source,&inventoryReason);if(!before)return refuse(inventoryReason?inventoryReason:"stock module inventory incomplete or customized");std::set<std::string> modules;for(const auto& item:*before)if(modulePath(item.first))modules.insert(item.first);if(modules.empty())return refuse("no stock loadable modules");
    out<<"Rebuild dependency indexes for "<<release<<" ("<<modules.size()<<" stock modules) using two isolated depmod runs. Only publishes a private recovery candidate; no live driver loads, unloads or boot writes. Type REBUILD DRIVER INDEXES: "<<std::flush;
    for(char c:std::string_view("REBUILD DRIVER INDEXES\n"))if(in.get()!=c)return refuse("not authorized");
    if(!privateDir(workspace,now)||!sameDir(dir,now)||!absent(dest)||stockInventory(source)!=before)return refuse("workspace or installed module inventory changed");
    auto tmp=workspace+"/.driver-XXXXXX";if(!mkdtemp(tmp.data()))return refuse("cannot create private working directory");struct stat made{};if(!privateDir(tmp,made))return refuse("working directory identity unavailable");
    struct Cleanup{std::string path;struct stat expected;~Cleanup(){struct stat s{};if(privateDir(path,s)&&sameDir(expected,s)){std::error_code e;fs::remove_all(path,e);}}} cleanup{tmp,made};
    const auto conf=tmp+"/config";if(!fs::create_directory(conf,ec)||ec)return refuse("cannot create empty stock configuration");
    std::optional<Inventory> first;
    for(const auto& run:{std::string("first"),std::string("second")}){const auto root=tmp+"/"+run,output=root+"/lib/modules/"+release;if(!fs::create_directories(output,ec)||ec)return refuse("cannot create isolated output directory");auto result=bounded("/usr/bin/kmod",{"-a","-C",conf,"-o",root,release},tmp,90,"depmod");if(!result.ok||!result.output.empty()){out<<"depmod failed, timed out or warned; no publication.\n";return 1;}auto generated=indexes(output);auto deps=smallFile(output+"/modules.dep");if(!generated||!deps||!validModuleDependencies(*deps,modules)){out<<"Generated indexes or dependency coverage invalid; no publication.\n";return 1;}if(first&&*first!=*generated){out<<"Independent regeneration differs; no publication.\n";return 1;}first=std::move(generated);}
    if(!privateDir(workspace,now)||!sameDir(dir,now)||!absent(dest)||stockInventory(source)!=before)return refuse("workspace or installed module inventory changed during recovery");
    const auto candidate=tmp+"/first/lib/modules/"+release;
    Fd outdir(open(candidate.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC)),parent(open(workspace.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));struct stat pinned{};if(outdir.v<0||parent.v<0||fstat(parent.v,&pinned)||!sameDir(dir,pinned))return refuse("publication directory identity unavailable");
    std::string manifest;for(const auto& [name,hash]:*first){Fd fd(openat(outdir.v,name.c_str(),O_RDONLY|O_NOFOLLOW|O_CLOEXEC));if(fd.v<0||fsync(fd.v))return refuse("cannot durably sync generated index");manifest+=hash+"  "+name+"\n";}
    auto recordManifest=[&](const char* name,const std::string& content){Fd receipt(openat(outdir.v,name,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600));if(receipt.v<0)return false;std::size_t sent=0;while(sent<content.size()){auto n=write(receipt.v,content.data()+sent,content.size()-sent);if(n<0&&errno==EINTR)continue;if(n<=0)return false;sent+=static_cast<std::size_t>(n);}return fsync(receipt.v)==0;};
    std::string sources;for(const auto& [name,hash]:*before)if(modulePath(name)||name=="modules.order"||name=="modules.builtin"||name=="modules.builtin.modinfo")sources+=hash+"  "+name+"\n";
    if(!recordManifest("SHA256SUMS",manifest)||!recordManifest("SOURCE-SHA256SUMS",sources)||fsync(outdir.v))return refuse("cannot durably record manifests");
#if defined(SYS_renameat2)
    if(syscall(SYS_renameat2,AT_FDCWD,candidate.c_str(),parent.v,leaf.c_str(),RENAME_NOREPLACE))return refuse("atomic no-overwrite publication failed");
#else
    return refuse("atomic no-overwrite publication unavailable");
#endif
    if(fsync(parent.v)){out<<"Publication durability uncertain; inspect recovery directory, do not retry blindly.\n";return 1;}
    out<<"Verified driver index recovery candidate: "<<dest<<"\n"<<modules.size()<<" module entries, "<<first->size()<<" generated indexes; two regenerations matched. Output and source SHA256 manifests included. No live driver state changed; offline integration and hardware qualification remain required.\n";return 0;
}
namespace {
bool canonicalUuid(std::string_view u){
    if(u.size()!=36)return false;
    bool nonzero=false;
    for(std::size_t i=0;i<u.size();++i){const auto c=u[i];if(i==8||i==13||i==18||i==23){if(c!='-')return false;}else{if(!((c>='0'&&c<='9')||(c>='a'&&c<='f')))return false;if(c!='0')nonzero=true;}}
    return nonzero;
}
bool writePrivateFile(int dir,const char* leaf,const std::string& bytes){
    Fd fd(openat(dir,leaf,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600));if(fd.v<0)return false;
    std::size_t n=0;while(n<bytes.size()){auto w=write(fd.v,bytes.data()+n,bytes.size()-n);if(w<0&&errno==EINTR)continue;if(w<=0)return false;n+=static_cast<std::size_t>(w);}return fsync(fd.v)==0;
}
}
std::optional<std::string> grubRescueConfig(std::string_view release,std::string_view bootUuid,std::string_view rootUuid,std::string_view layout){
    if(!validKernelRelease(release)||!canonicalUuid(bootUuid)||!canonicalUuid(rootUuid)||(layout!="root-boot"&&layout!="separate-boot")||((layout=="root-boot")!=(bootUuid==rootUuid)))return {};
    const std::string rel(release),base=(layout=="root-boot"?"/boot/":"/")+std::string("SysPulse-rescue-")+rel;
    return "# SysPulse reviewed rescue candidate; no installation.\n# Only after a user explicitly launches this candidate, select the reviewed entry.\nset default=0\nset timeout=10\nmenuentry 'SysPulse rescue "+rel+"' {\n    insmod ext2\n    search --no-floppy --fs-uuid --set=root "+std::string(bootUuid)+"\n    linux "+base+"/vmlinuz-"+rel+" root=UUID="+std::string(rootUuid)+" ro\n    initrd "+base+"/initrd.img-"+rel+"\n}\n";
}
bool validX86KernelHeader(std::string_view b,std::string_view release){
    if(!validKernelRelease(release)||b.size()<0x210||static_cast<unsigned char>(b[0x1fe])!=0x55||static_cast<unsigned char>(b[0x1ff])!=0xaa||b.substr(0x202,4)!="HdrS")return false;
    auto u16=[&](std::size_t n){return static_cast<unsigned>(static_cast<unsigned char>(b[n]))|(static_cast<unsigned>(static_cast<unsigned char>(b[n+1]))<<8);};
    if(u16(0x206)<0x0200||!u16(0x20e))return false;
    const std::size_t off=0x200+u16(0x20e);if(off>=b.size())return false;
    auto version=b.substr(off,std::min<std::size_t>(b.size()-off,512));auto end=version.find('\0');if(end==version.npos)return false;version=version.substr(0,end);
    return version==release||(version.size()>release.size()&&version.substr(0,release.size())==release&&version[release.size()]==' ');
}
// Structural PE32+ admission only; never asserts a firmware boot or signature.
bool validX64EfiApplication(std::string_view b){
    if(b.size()<512||b.size()>cap||b.substr(0,2)!="MZ")return false;
    auto u16=[&](std::size_t n){return static_cast<unsigned>(static_cast<unsigned char>(b[n]))|(static_cast<unsigned>(static_cast<unsigned char>(b[n+1]))<<8);};
    auto u32=[&](std::size_t n){return static_cast<std::uint64_t>(u16(n))|(static_cast<std::uint64_t>(u16(n+2))<<16);};
    const auto pe=u32(0x3c);if(pe<64||pe>b.size()-24||b.substr(pe,4)!=std::string_view("PE\0\0",4)||u16(pe+4)!=0x8664)return false;
    const auto n=u16(pe+6),optSize=u16(pe+20),flags=u16(pe+22);const auto opt=pe+24;
    if(!n||n>96||!(flags&2)||optSize<112||optSize>b.size()-opt||u16(opt)!=0x20b||u16(opt+68)!=10)return false;
    const auto entry=u32(opt+16),image=u32(opt+56),headers=u32(opt+60),table=opt+optSize;
    if(!entry||!image||entry>=image||!headers||headers>b.size()||headers>image||table>headers||n>(headers-table)/40)return false;
    bool executable=false;std::vector<std::pair<std::uint64_t,std::uint64_t>> ranges;
    for(unsigned i=0;i<n;i++){
        const auto off=table+40*i,vs=u32(off+8),va=u32(off+12),raw=u32(off+16),ptr=u32(off+20),character=u32(off+36);
        const auto span=std::max(vs,raw);if(va>=image||span>image-va)return false;
        if(raw){if(ptr<headers||ptr>b.size()||raw>b.size()-ptr)return false;for(const auto& r:ranges)if(ptr<r.second&&r.first<ptr+raw)return false;ranges.emplace_back(ptr,ptr+raw);}
        if((character&0x20000000)&&raw&&entry>=va&&entry-va<raw&&entry-va<span)executable=true;
    }
    return executable;
}
int buildGrubRescueBundle(const std::string& release,const std::string& workspace,const std::string& bootUuid,const std::string& rootUuid,const std::string& layout,const std::string& kernelHash,const std::string& initramfsHash,std::istream& in,std::ostream& out){
    auto refuse=[&](const char* msg){out<<"REFUSED: "<<msg<<". No live boot changes.\n";return 2;};
    auto config=grubRescueConfig(release,bootUuid,rootUuid,layout);struct stat parentStat{},now{};
    if(!ordinary()||!config||!safeWorkspace(workspace)||!privateDir(workspace,parentStat))return refuse("ordinary account, valid ext4 layout and private workspace required");
    const auto leaf="SysPulse-rescue-"+release, dest=workspace+"/"+leaf,kernel="vmlinuz-"+release,initrd="initrd.img-"+release;
    if(!absent(dest)||!trusted("/usr/bin/lsinitramfs")||!trusted("/usr/bin/unmkinitramfs"))return refuse("output exists or trusted archive inspector unavailable");
    std::error_code ec;auto space=fs::space(workspace,ec);if(ec||space.available<512ULL*1024*1024)return refuse("512 MiB free space required");
    if(digest(workspace+"/"+kernel)!=kernelHash||kernelHash.empty()||digest(workspace+"/"+initrd)!=initramfsHash||initramfsHash.empty())return refuse("input digest mismatch; use independently authenticated hashes");
    out<<"Build isolated rescue directory "<<dest<<". Plain ext4 root/boot only; no encryption, LVM, RAID, Secure Boot or firmware repair qualification.\nKernel SHA256: "<<kernelHash<<"\nInitramfs SHA256: "<<initramfsHash<<"\n"<<*config<<"If trusted GRUB EFI tools and modules are present, also generate an unsigned x86-64 EFI recovery candidate in this workspace. Secure Boot is not qualified. No installation, mount, boot-sector or NVRAM changes. Type BUILD GRUB RESCUE: "<<std::flush;
    for(char c:std::string_view("BUILD GRUB RESCUE\n"))if(in.get()!=c)return refuse("not authorized");
    if(!privateDir(workspace,now)||!sameDir(parentStat,now)||!absent(dest))return refuse("workspace changed after review");
    auto tmp=workspace+"/.grub-rescue-XXXXXX";if(!mkdtemp(tmp.data()))return refuse("cannot create private work directory");struct stat created{};if(!privateDir(tmp,created))return refuse("cannot identify work directory");
    struct Cleanup{std::string path;struct stat expected;~Cleanup(){struct stat current{};if(privateDir(path,current)&&sameDir(expected,current)){std::error_code e;fs::remove_all(path,e);}}} cleanup{tmp,created};
    BackupReview a,b;if(!a.prepareVerified(workspace+"/"+kernel,tmp+"/"+kernel,kernelHash)||!b.prepareVerified(workspace+"/"+initrd,tmp+"/"+initrd,initramfsHash))return refuse("source review failed");
    auto ka=a.apply(),ia=b.apply();if(!ka.published||!ka.durable||ka.sha256!=kernelHash||!ia.published||!ia.durable||ia.sha256!=initramfsHash)return refuse("copy or digest verification failed");
    Fd kernelFd(open((tmp+"/"+kernel).c_str(),O_RDONLY|O_NOFOLLOW|O_CLOEXEC));std::array<char,0x10200> header{};auto n=kernelFd.v<0?-1:pread(kernelFd.v,header.data(),header.size(),0);
    if(n<=0||!validX86KernelHeader(std::string_view(header.data(),static_cast<std::size_t>(n)),release))return refuse("kernel is not the matching x86 Linux boot image");
    auto listing=bounded("/usr/bin/lsinitramfs",{tmp+"/"+initrd},tmp,45);if(!listing.ok||!validInitramfsListing(listing.output,release))return refuse("initramfs archive or matching module index not verified");
    Fd work(open(tmp.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC)),parent(open(workspace.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));struct stat pinned{},workPinned{};
    if(work.v<0||parent.v<0||fstat(parent.v,&pinned)||!sameDir(parentStat,pinned)||fstat(work.v,&workPinned)||!sameDir(created,workPinned))return refuse("publication identities unavailable");
    if(!writePrivateFile(work.v,"grub.cfg.candidate",*config))return refuse("cannot durably write configuration");
    bool syntax=false;if(trusted("/usr/bin/grub-script-check")){auto checked=bounded("/usr/bin/grub-script-check",{tmp+"/grub.cfg.candidate"},tmp,15);if(!checked.ok||!checked.output.empty())return refuse("GRUB syntax checker failed or warned");syntax=true;}
    const auto cfgHash=digest(tmp+"/grub.cfg.candidate");if(cfgHash.empty()||digest(tmp+"/"+kernel)!=kernelHash||digest(tmp+"/"+initrd)!=initramfsHash||digest(workspace+"/"+kernel)!=kernelHash||digest(workspace+"/"+initrd)!=initramfsHash)return refuse("artifact changed during recovery");
    // A config is not a bootloader. Generate an EFI binary only with stock tools;
    // no ESP or firmware access, and no signing or Secure Boot bypass.
    std::string efiHash;struct stat platform{};
    if(syntax&&trusted("/usr/bin/grub-mkstandalone")&&trusted("/usr/bin/grub-file")&&
       !lstat("/usr/lib/grub/x86_64-efi",&platform)&&S_ISDIR(platform.st_mode)&&platform.st_uid==0&&!(platform.st_mode&0022)){
        const auto efi=tmp+"/BOOTX64.EFI.candidate";
        auto generated=bounded("/usr/bin/grub-mkstandalone",{"--format=x86_64-efi","--directory=/usr/lib/grub/x86_64-efi","--output="+efi,"boot/grub/grub.cfg="+tmp+"/grub.cfg.candidate"},tmp,120);
        if(!generated.ok)return refuse("GRUB EFI generation failed or timed out");
        efiHash=digest(efi);if(efiHash.empty())return refuse("invalid generated EFI file");
        Fd ef(open(efi.c_str(),O_RDONLY|O_NOFOLLOW|O_CLOEXEC));struct stat efiStat{};
        if(ef.v<0||fstat(ef.v,&efiStat)||!S_ISREG(efiStat.st_mode)||efiStat.st_uid!=getuid()||efiStat.st_nlink!=1||efiStat.st_size<=0||efiStat.st_size>64LL*1024*1024)return refuse("EFI candidate identity or size invalid");
        std::string bytes(static_cast<std::size_t>(efiStat.st_size),'\0');std::size_t received=0;
        while(received<bytes.size()){auto count=read(ef.v,bytes.data()+received,bytes.size()-received);if(count<0&&errno==EINTR)continue;if(count<=0)return refuse("EFI candidate read failed");received+=static_cast<std::size_t>(count);}
        auto type=bounded("/usr/bin/grub-file",{"--is-x86_64-efi",efi},tmp,15);
        if(!validX64EfiApplication(bytes)||!type.ok||!unchanged(efi,efiStat)||digest(efi)!=efiHash)return refuse("EFI structural or independent type validation failed");
        if(fsync(ef.v))return refuse("EFI durability failed");
        if(digest(tmp+"/grub.cfg.candidate")!=cfgHash||digest(tmp+"/"+kernel)!=kernelHash||digest(tmp+"/"+initrd)!=initramfsHash||digest(workspace+"/"+kernel)!=kernelHash||digest(workspace+"/"+initrd)!=initramfsHash)return refuse("source or output changed during EFI generation");
    }
    const std::string status=std::string("GRUB_SYNTAX=")+(syntax?"PASSED":"UNAVAILABLE")+"\nEFI_IMAGE="+(efiHash.empty()?"UNAVAILABLE":"STRUCTURE_VERIFIED_UNSIGNED")+"\nBOOT_TEST=NOT_RUN\nINSTALLATION=NOT_PERFORMED\nTarget UUIDs are user-supplied, not independently verified. Plain ext4 only; no LUKS/LVM/RAID or Secure Boot qualification. Do not install or boot automatically.\n";
    if(!writePrivateFile(work.v,"QUALIFICATION.txt",status))return refuse("cannot record qualification status");
    const auto statusHash=digest(tmp+"/QUALIFICATION.txt");if(statusHash.empty()||!writePrivateFile(work.v,"SHA256SUMS",kernelHash+"  "+kernel+"\n"+initramfsHash+"  "+initrd+"\n"+cfgHash+"  grub.cfg.candidate\n"+statusHash+"  QUALIFICATION.txt\n"+(efiHash.empty()?"":efiHash+"  BOOTX64.EFI.candidate\n"))||fsync(work.v))return refuse("manifest or directory sync failed");
    if(!privateDir(workspace,now)||!sameDir(parentStat,now)||!privateDir(tmp,now)||!sameDir(created,now)||!absent(dest))return refuse("publication identity changed");
#if defined(SYS_renameat2)
    if(syscall(SYS_renameat2,parent.v,fs::path(tmp).filename().c_str(),parent.v,leaf.c_str(),RENAME_NOREPLACE))return refuse("atomic no-overwrite publication failed");
#else
    return refuse("atomic no-overwrite publication unavailable");
#endif
    if(fsync(parent.v)){out<<"Publication durability uncertain; inspect recovery directory; do not retry blindly.\n";return 1;}
    out<<"Recovery bundle: "<<dest<<"\nKernel header, initramfs structure and file hashes verified. "<<(syntax?"GRUB syntax checked; actual boot unverified.":"GRUB syntax checker unavailable; UNQUALIFIED candidate, not boot-ready.")<<(efiHash.empty()?" EFI binary unavailable.":" Unsigned EFI candidate structurally verified; firmware boot not tested.")<<" No live boot writes.\n";
    return syntax&&!efiHash.empty()?0:3;
}

}
