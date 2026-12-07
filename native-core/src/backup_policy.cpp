// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/backup_policy.hpp"
#include "private_preferences.hpp"
#include "syspulse/native/backup_media.hpp"
#include "syspulse/native/update_check.hpp"
#include <sys/sysmacros.h>
#include "syspulse/native/admin_session.hpp"
#include "syspulse/native/appearance.hpp"
#include "syspulse/native/gui_scale.hpp"
#include "syspulse/native/child_capture.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <ctime>
#include <cerrno>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <set>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <linux/fs.h>
#include <pwd.h>
#include <unistd.h>
#include <openssl/evp.h>
#include <json-c/json.h>
namespace syspulse::native {
namespace fs=std::filesystem;
namespace {
struct FD{int fd;~FD(){if(fd>=0)close(fd);}explicit FD(int f):fd(f){}FD(const FD&)=delete;FD& operator=(const FD&)=delete;};
bool hex(std::string_view s){return !s.empty()&&std::all_of(s.begin(),s.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');});}
std::string hexBytes(const unsigned char* p,size_t n){std::string s;for(size_t i=0;i<n;++i){constexpr char h[]="0123456789abcdef";s+=h[p[i]>>4];s+=h[p[i]&15];}return s;}
std::string nonce(){unsigned char b[16];return getrandom(b,sizeof b,0)==sizeof b?hexBytes(b,sizeof b):std::string{};}
bool uuidOk(std::string_view s){if(s.size()!=36)return false;for(size_t i=0;i<s.size();++i){if(i==8||i==13||i==18||i==23){if(s[i]!='-')return false;}else if(!hex(s.substr(i,1)))return false;}return true;}
bool nameOk(std::string_view s){if(s.size()!=19)return false;for(size_t i=0;i<s.size();++i){char c=s[i];if(i==4||i==7||i==13||i==16){if(c!='-')return false;}else if(i==10){if(c!='_')return false;}else if(c<'0'||c>'9')return false;}return true;}
bool publishedBackup(const std::string& p){auto name=fs::path(p).filename().string();for(std::string_view prefix:{"backup-","app-","restored-"})if(name.rfind(prefix,0)==0&&name.size()==prefix.size()+32&&hex(std::string_view(name).substr(prefix.size())))return true;return false;}
bool ordinary(){return getuid()!=0&&getuid()==geteuid()&&getgid()==getegid();}
bool cleanPath(const std::string& p){return p.size()>1&&p.size()<=4096&&p[0]=='/'&&std::all_of(p.begin(),p.end(),[](unsigned char c){return c>=32&&c<127;});}
bool dir(const std::string& p,struct stat& st,bool priv){std::error_code ec;return cleanPath(p)&&fs::canonical(p,ec).string()==p&&!ec&&!lstat(p.c_str(),&st)&&S_ISDIR(st.st_mode)&&st.st_uid==getuid()&&!(st.st_mode&0022)&&(!priv||(st.st_mode&0777)==0700);}
bool identical(const struct stat& a,const struct stat& b){return a.st_dev==b.st_dev&&a.st_ino==b.st_ino&&a.st_size==b.st_size&&a.st_mtim.tv_sec==b.st_mtim.tv_sec&&a.st_mtim.tv_nsec==b.st_mtim.tv_nsec&&a.st_ctim.tv_sec==b.st_ctim.tv_sec&&a.st_ctim.tv_nsec==b.st_ctim.tv_nsec;}
bool sameDir(const struct stat& a,const struct stat& b){return a.st_dev==b.st_dev&&a.st_ino==b.st_ino;}
bool inside(const std::string& a,const std::string& b){return a==b||a.rfind(b+"/",0)==0;}
constexpr uint64_t byteCap=16ULL*1024*1024*1024;constexpr size_t countCap=100000;
// Root-owned configuration is the only authority for selecting a snapshot device.
std::string configuredUuid(){
 struct stat parent{},s{},end{};if(lstat("/etc/timeshift",&parent)||!S_ISDIR(parent.st_mode)||parent.st_uid!=0||(parent.st_mode&0022))return {};
 FD f(open("/etc/timeshift/timeshift.json",O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK));if(f.fd<0||fstat(f.fd,&s)||!S_ISREG(s.st_mode)||s.st_uid!=0||(s.st_mode&0022)||s.st_nlink!=1||s.st_size<=0||s.st_size>65536)return {};
 std::string bytes(static_cast<size_t>(s.st_size),'\0');size_t pos=0;while(pos<bytes.size()){auto n=read(f.fd,bytes.data()+pos,bytes.size()-pos);if(n<0&&errno==EINTR)continue;if(n<=0)return {};pos+=n;}if(fstat(f.fd,&end)||!identical(s,end))return {};
 auto parsed=approvedSnapshotConfig(bytes);if(!parsed)return {};auto uuid=*parsed;
 return uuid;
}
// Fail closed when the target overlaps a protected mounted filesystem's
// underlying kernel disk, including partitions and stacked block devices.
std::string deviceNumber(dev_t d){return std::to_string(major(d))+":"+std::to_string(minor(d));}
bool snapshotMediaReady(const std::string& uuid){
 struct stat target{};if(!uuidOk(uuid)||stat(("/dev/disk/by-uuid/"+uuid).c_str(),&target)||!S_ISBLK(target.st_mode))return false;
 std::vector<std::string> protectedDevices;
 for(const char* path:{"/","/boot","/boot/efi","/usr","/var","/etc","/opt","/srv","/root","/home"}){
  struct stat st{};if(stat(path,&st)){if(errno==ENOENT&&std::string_view(path)!="/")continue;return false;}if(!S_ISDIR(st.st_mode))return false;
  auto id=deviceNumber(st.st_dev);if(std::find(protectedDevices.begin(),protectedDevices.end(),id)==protectedDevices.end())protectedDevices.push_back(id);
 }
 return separateBackupDisks("/sys",deviceNumber(target.st_rdev),protectedDevices);
}
Result trustedRecoveryCommand(const char* exe,const std::vector<std::string>& args,int seconds,size_t cap){
 if(!adminTrustedExecutable(exe))return {125,false,"Trusted recovery utility unavailable"};
 // Broker/helper runs with sanitized privileges. No caller environment passed to Timeshift.
 std::vector<char*> av{const_cast<char*>(exe)};for(auto& a:args)av.push_back(const_cast<char*>(a.c_str()));av.push_back(nullptr);
 char path[]="PATH=/usr/sbin:/usr/bin:/sbin:/bin",lc[]="LC_ALL=C",home[]="HOME=/root";char* env[]{path,lc,home,nullptr};int p[2];if(pipe2(p,O_CLOEXEC))return {125,false,{}};FD rd(p[0]),wr(p[1]);
 auto pid=fork();if(pid<0)return {125,false,{}};if(pid==0){if(setpgid(0,0)||chdir("/"))_exit(126);umask(0077);int n=open("/dev/null",O_RDONLY);if(n<0||dup2(n,0)<0||dup2(wr.fd,1)<0||dup2(wr.fd,2)<0)_exit(126);close(n);execve(exe,av.data(),env);_exit(127);}
 setpgid(pid,pid);close(wr.fd);wr.fd=-1;Result r{125,false,{}};auto until=std::chrono::steady_clock::now()+std::chrono::seconds(seconds);bool eof=false,done=false;int status=0;std::array<char,4096> b{};int flags=fcntl(rd.fd,F_GETFL);bool good=flags>=0&&fcntl(rd.fd,F_SETFL,flags|O_NONBLOCK)==0;
 while(good&&std::chrono::steady_clock::now()<until){pollfd poller{rd.fd,POLLIN|POLLHUP,0};if(!eof){int n=poll(&poller,1,50);if(n<0&&errno!=EINTR){good=false;break;}if(n>0){for(;;){auto x=read(rd.fd,b.data(),b.size());if(x>0){if(static_cast<size_t>(x)>cap-r.output.size()){good=false;r.truncated=true;break;}r.output.append(b.data(),static_cast<size_t>(x));}else if(!x){eof=true;break;}else if(errno==EINTR)continue;else if(errno==EAGAIN)break;else{good=false;break;}}}}else usleep(10000);if(!done){auto w=waitpid(pid,&status,WNOHANG);if(w==pid)done=true;else if(w<0&&errno!=EINTR)good=false;}if(eof&&done)break;}
 if(!good||!eof||!done){kill(-pid,SIGKILL);if(!done)while(waitpid(pid,&status,0)<0&&errno==EINTR){}r.truncated=true;return r;}if(WIFEXITED(status))r.code=WEXITSTATUS(status);return r;
}
Result timeshift(const std::vector<std::string>& args){return trustedRecoveryCommand("/usr/bin/timeshift",args,args.front()=="--create"?600:30,4*1024*1024);}
Result packageCheck(const std::vector<std::string>& args){
 if(args==std::vector<std::string>{"--audit"})return trustedRecoveryCommand("/usr/bin/dpkg",args,30,65536);
 if(args==std::vector<std::string>{"-s","-o","Debug::NoLocking=true","check"})return trustedRecoveryCommand("/usr/bin/apt-get",args,45,65536);
 return {125,false,{}};
}
std::string hashFile(const fs::path& p,const struct stat& s){FD f(open(p.c_str(),O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK));struct stat before{},after{};if(f.fd<0||fstat(f.fd,&before)||!identical(s,before)||!S_ISREG(before.st_mode)||before.st_uid!=getuid()||before.st_nlink!=1)return {};auto* raw=EVP_MD_CTX_new();if(!raw)return {};std::unique_ptr<EVP_MD_CTX,decltype(&EVP_MD_CTX_free)> c(raw,EVP_MD_CTX_free);if(EVP_DigestInit_ex(c.get(),EVP_sha256(),nullptr)!=1)return {};std::array<unsigned char,65536> b{};uint64_t total=0;for(;;){auto n=read(f.fd,b.data(),b.size());if(n<0&&errno==EINTR)continue;if(n<0)return {};if(!n)break;total+=n;if(total>static_cast<uint64_t>(s.st_size)||EVP_DigestUpdate(c.get(),b.data(),n)!=1)return {};}unsigned char h[32];unsigned len=0;if(total!=static_cast<uint64_t>(s.st_size)||fstat(f.fd,&after)||!identical(before,after)||EVP_DigestFinal_ex(c.get(),h,&len)!=1||len!=32)return {};return hexBytes(h,len);}
struct Entry{std::string rel;struct stat st;std::string hash;};
std::optional<std::vector<Entry>> inventory(const std::string& root,const std::vector<std::string>& selected={}){
 struct stat base{};if(!dir(root,base,false))return {};std::vector<Entry> list;uint64_t total=0;std::error_code ec;
 auto add=[&](const fs::path& p){struct stat s{};auto rel=p.lexically_relative(root).string();if(rel.empty()||rel.size()>4096||rel[0]=='/'||std::any_of(rel.begin(),rel.end(),[](unsigned char c){return c<32||c>=127;})||list.size()>=countCap||lstat(p.c_str(),&s)||s.st_uid!=getuid()||s.st_dev!=base.st_dev||(s.st_mode&07000)||(s.st_mode&0022)||(!S_ISDIR(s.st_mode)&&!S_ISREG(s.st_mode)))return false;std::string hash;if(S_ISREG(s.st_mode)){if(s.st_nlink!=1||s.st_size<0||static_cast<uint64_t>(s.st_size)>byteCap-total)return false;total+=s.st_size;hash=hashFile(p,s);if(hash.empty())return false;}list.push_back({rel,s,hash});return true;};
 auto walk=[&](const fs::path& p){for(fs::recursive_directory_iterator i(p,ec),end;!ec&&i!=end;i.increment(ec)){if(!add(i->path()))return false;}return !ec;};
 if(selected.empty()){if(!walk(root))return {};}else for(auto& name:selected){fs::path p=fs::path(root)/name;struct stat st{};if(lstat(p.c_str(),&st)){if(errno==ENOENT)continue;return {};}if(!add(p)||(S_ISDIR(st.st_mode)&&!walk(p)))return {};}
 std::sort(list.begin(),list.end(),[](const Entry& a,const Entry& b){return a.rel<b.rel;});return list;
}
std::string manifest(const std::vector<Entry>& list){std::ostringstream o;o<<"SYSPULSE_TREE_V1\n";for(auto& e:list)o<<(S_ISDIR(e.st.st_mode)?'D':'F')<<' '<<(e.st.st_mode&0777)<<' '<<(S_ISDIR(e.st.st_mode)?0:e.st.st_size)<<' '<<e.st.st_mtim.tv_sec<<'.'<<e.st.st_mtim.tv_nsec<<' '<<e.hash<<' '<<e.rel<<'\n';return o.str();}
bool writeManifest(const std::string& p,const std::string& text){FD fd(open(p.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600));if(fd.fd<0)return false;size_t pos=0;while(pos<text.size()){auto n=write(fd.fd,text.data()+pos,text.size()-pos);if(n<0&&errno==EINTR)continue;if(n<=0)return false;pos+=n;}return !fsync(fd.fd);}
std::optional<std::string> readManifest(const std::string& p){struct stat s{};FD fd(open(p.c_str(),O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK));if(fd.fd<0||fstat(fd.fd,&s)||!S_ISREG(s.st_mode)||s.st_uid!=getuid()||s.st_nlink!=1||s.st_size<=0||s.st_size>64*1024*1024)return {};std::string text(s.st_size,'\0');size_t pos=0;while(pos<text.size()){auto n=read(fd.fd,text.data()+pos,text.size()-pos);if(n<0&&errno==EINTR)continue;if(n<=0)return {};pos+=n;}struct stat after{};if(fstat(fd.fd,&after)||!identical(s,after))return {};return text;}
bool syncDir(const fs::path& p){FD f(open(p.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));return f.fd>=0&&!fsync(f.fd);}
bool copyTree(const std::string& source,const std::string& workspace,const std::string& name,const std::vector<std::string>& selected,const std::optional<std::string>& expected,std::string& receipt){
 struct stat src{},dest{};if(!ordinary()||!dir(source,src,false)||!dir(workspace,dest,true)||inside(source,workspace)||(inside(workspace,source)&&selected.empty()))return false;
 auto entries=inventory(source,selected);if(!entries)return false;
 uint64_t bytes=0;for(const auto& e:*entries)if(S_ISREG(e.st.st_mode))bytes+=static_cast<uint64_t>(e.st.st_size);std::error_code spaceError;auto available=fs::space(workspace,spaceError);if(spaceError||available.available<bytes+64ULL*1024*1024)return false;const auto text=manifest(*entries);if(text.size()>64*1024*1024)return false;if(expected&&*expected!=text)return false;
 const auto tag=nonce();if(tag.empty())return false;const std::string stage=workspace+"/.pending-"+tag,output=workspace+"/"+name;FD workspaceFd(open(workspace.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));struct stat current{};if(workspaceFd.fd<0||fstat(workspaceFd.fd,&current)||!sameDir(dest,current)||mkdirat(workspaceFd.fd,(".pending-"+tag).c_str(),0700))return false;
 const auto payload=stage+"/payload";if(mkdir(payload.c_str(),0700))return false;
 // A failed/interrupted operation stays visibly pending; never delete or publish it as a backup.
 for(auto& e:*entries){auto p=fs::path(payload)/e.rel;auto srcPath=fs::path(source)/e.rel;struct stat before{};if(lstat(srcPath.c_str(),&before)||!identical(e.st,before))return false;if(S_ISDIR(e.st.st_mode)){if(mkdir(p.c_str(),0700))return false;continue;}
 FD in(open(srcPath.c_str(),O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK)),out(open(p.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600));if(in.fd<0||out.fd<0||fstat(in.fd,&before)||!identical(e.st,before))return false;std::array<char,65536> b{};uint64_t count=0;for(;;){auto n=read(in.fd,b.data(),b.size());if(n<0&&errno==EINTR)continue;if(n<0)return false;if(!n)break;count+=n;if(count>static_cast<uint64_t>(e.st.st_size))return false;size_t pos=0;while(pos<static_cast<size_t>(n)){auto w=write(out.fd,b.data()+pos,n-pos);if(w<0&&errno==EINTR)continue;if(w<=0)return false;pos+=w;}}
 struct timespec ts[2]{e.st.st_atim,e.st.st_mtim};
 if(count!=static_cast<uint64_t>(e.st.st_size)||fstat(in.fd,&before)||!identical(e.st,before)||fchmod(out.fd,e.st.st_mode&0777)||futimens(out.fd,ts)||fsync(out.fd))return false;}
 for(auto it=entries->rbegin();it!=entries->rend();++it)if(S_ISDIR(it->st.st_mode)){auto p=fs::path(payload)/it->rel;FD f(open(p.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));struct timespec ts[2]{it->st.st_atim,it->st.st_mtim};if(f.fd<0||fchmod(f.fd,it->st.st_mode&0777)||futimens(f.fd,ts)||fsync(f.fd))return false;}
 auto verify=inventory(payload),fresh=inventory(source,selected);if(!verify||!fresh||manifest(*verify)!=text||manifest(*fresh)!=text||!writeManifest(stage+"/manifest",text)||!syncDir(payload)||!syncDir(stage)||!dir(workspace,current,true)||!sameDir(dest,current)||!dir(source,current,false)||!sameDir(src,current))return false;
 if(syscall(SYS_renameat2,workspaceFd.fd,(".pending-"+tag).c_str(),workspaceFd.fd,name.c_str(),RENAME_NOREPLACE)||fsync(workspaceFd.fd))return false;
 receipt=output;return true;
}
}
std::optional<std::string> approvedSnapshotConfig(std::string_view bytes){
 if(bytes.empty()||bytes.size()>65536||bytes.find('\0')!=bytes.npos)return {};
 auto* t=json_tokener_new();if(!t)return {};json_tokener_set_flags(t,JSON_TOKENER_STRICT);auto* raw=json_tokener_parse_ex(t,bytes.data(),static_cast<int>(bytes.size()));bool ok=json_tokener_get_error(t)==json_tokener_success&&json_tokener_get_parse_end(t)==bytes.size();json_tokener_free(t);std::unique_ptr<json_object,decltype(&json_object_put)> o(raw,json_object_put);
 if(!ok||!o||!json_object_is_type(o.get(),json_type_object))return {};
 auto text=[&](const char* key)->std::optional<std::string>{json_object* v=nullptr;if(!json_object_object_get_ex(o.get(),key,&v)||!json_object_is_type(v,json_type_string))return {};return std::string(json_object_get_string(v),json_object_get_string_len(v));};
 auto uuid=text("backup_device_uuid");if(!uuid||!uuidOk(*uuid)||text("btrfs_mode")!=std::optional<std::string>("false")||text("do_first_run")!=std::optional<std::string>("false"))return {};
 json_object* filters=nullptr;if(!json_object_object_get_ex(o.get(),"exclude",&filters)||!json_object_is_type(filters,json_type_array)||json_object_array_length(filters)>256)return {};
 for(size_t i=0;i<json_object_array_length(filters);++i){auto* value=json_object_array_get_idx(filters,i);if(!value||!json_object_is_type(value,json_type_string))return {};std::string v(json_object_get_string(value),json_object_get_string_len(value));if(v.rfind("+ ",0)==0||v.rfind("- ",0)==0)v.erase(0,2);if(v.empty()||v.find("..")!=v.npos||v.find('\\')!=v.npos||!std::all_of(v.begin(),v.end(),[](unsigned char c){return c>=32&&c<127;})||!(v=="/home"||v=="/root"||v.rfind("/home/",0)==0||v.rfind("/root/",0)==0))return {};}
 json_object* apps=nullptr;if(json_object_object_get_ex(o.get(),"exclude-apps",&apps)&&(!json_object_is_type(apps,json_type_array)||json_object_array_length(apps)!=0))return {};
 return uuid;
}
std::optional<std::string> listedSnapshot(std::string_view listing,std::string_view comment){if(listing.size()>4*1024*1024||comment.empty()||listing.find('\0')!=listing.npos)return {};std::optional<std::string> found;std::istringstream in{std::string(listing)};std::string line;while(std::getline(in,line)){std::istringstream row(line);std::string num,arrow,name,tag,desc,extra;if(!(row>>num>>arrow>>name>>tag>>desc))continue;if(desc!=comment)continue;if(row>>extra||num.empty()||!std::all_of(num.begin(),num.end(),[](char c){return c>='0'&&c<='9';})||arrow!=">"||!nameOk(name)||tag!="O"||found)return {};found=name;}return found;}
std::optional<std::string> createReviewedSnapshot(std::string_view uuid,std::string_view random,const SnapshotRunner& run){if(!uuidOk(uuid)||random.size()!=32||!hex(random))return {};std::string u(uuid),comment="SysPulse-prechange-"+std::string(random);auto before=run({"--list","--snapshot-device",u});if(before.code||before.truncated||before.output.find(comment)!=before.output.npos)return {};auto create=run({"--create","--snapshot-device",u,"--comments",comment,"--tags","O","--scripted"});if(create.code||create.truncated||create.output.find("Snapshot saved successfully")==create.output.npos)return {};auto after=run({"--list","--snapshot-device",u});if(after.code||after.truncated)return {};auto id=listedSnapshot(after.output,comment);if(!id||before.output.find(*id)!=before.output.npos)return {};return id;}
SystemSnapshotGuard::~SystemSnapshotGuard(){if(ledgerFd_>=0)close(ledgerFd_);if(lockFd>=0)close(lockFd);}
bool persistSnapshotReceiptAt(int d,std::string_view uuid,std::string_view snapshot,std::string_view token,std::string_view purpose){
 if(!uuidOk(uuid)||!nameOk(snapshot)||token.size()!=32||!hex(token)||purpose.empty()||purpose.size()>64||!std::all_of(purpose.begin(),purpose.end(),[](char c){return (c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-';}))return false;
 struct stat st{};if(fstat(d,&st)||!S_ISDIR(st.st_mode)||st.st_uid!=getuid()||(st.st_mode&0777)!=0700)return false;
 const auto final="snapshot-"+std::string(token),pending=".pending-"+std::string(token);
 FD f(openat(d,pending.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600));if(f.fd<0)return false;
 const auto text="SYSPULSE_SNAPSHOT_V1\nstatus=prechange-only\nprovider=timeshift-rsync\nuuid="+std::string(uuid)+"\nsnapshot="+std::string(snapshot)+"\npurpose="+std::string(purpose)+"\ncreated="+std::to_string(std::time(nullptr))+"\nrestore-qualified=no\n";
 size_t pos=0;while(pos<text.size()){auto n=write(f.fd,text.data()+pos,text.size()-pos);if(n<0&&errno==EINTR)continue;if(n<=0)return false;pos+=static_cast<size_t>(n);}
 return !fsync(f.fd)&&!syscall(SYS_renameat2,d,pending.c_str(),d,final.c_str(),RENAME_NOREPLACE)&&!fsync(d);
}
namespace {
constexpr char ledgerName[]="syspulse-system-snapshots";
constexpr char activeName[]="active-critical-mutation";
bool validToken(std::string_view t){return t.size()==32&&hex(t);}
bool privateLedger(int d){struct stat s{};return !fstat(d,&s)&&S_ISDIR(s.st_mode)&&s.st_uid==getuid()&&(s.st_mode&0777)==0700;}
std::optional<std::string> ledgerText(int d,const std::string& name){
 FD f(openat(d,name.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC));struct stat st{},after{};
 if(f.fd<0||fstat(f.fd,&st)||!S_ISREG(st.st_mode)||st.st_uid!=getuid()||(st.st_mode&0777)!=0600||st.st_nlink!=1||st.st_size<=0||st.st_size>4096)return {};
 std::string text(static_cast<size_t>(st.st_size),'\0');size_t pos=0;
 while(pos<text.size()){auto n=read(f.fd,text.data()+pos,text.size()-pos);if(n<0&&errno==EINTR)continue;if(n<=0)return {};pos+=static_cast<size_t>(n);}
 if(fstat(f.fd,&after)||!identical(st,after))return {};
 return text;
}
std::optional<std::string> snapshotText(int d,std::string_view token){
 if(!validToken(token))return {};
 auto text=ledgerText(d,"snapshot-"+std::string(token));if(!text)return {};
 std::istringstream stream(*text);std::vector<std::string> lines;std::string line;while(std::getline(stream,line))lines.push_back(line);
 if(lines.size()!=8||lines[0]!="SYSPULSE_SNAPSHOT_V1"||lines[1]!="status=prechange-only"||lines[2]!="provider=timeshift-rsync"||lines[3].rfind("uuid=",0)||!uuidOk(std::string_view(lines[3]).substr(5))||lines[4].rfind("snapshot=",0)||!nameOk(std::string_view(lines[4]).substr(9))||lines[5].rfind("purpose=",0)||lines[6].rfind("created=",0)||lines[7]!="restore-qualified=no"||text->back()!='\n')return {};
 auto purpose=std::string_view(lines[5]).substr(8),created=std::string_view(lines[6]).substr(8);
 if(purpose.empty()||purpose=="manual"||purpose.size()>64||!std::all_of(purpose.begin(),purpose.end(),[](char c){return (c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-';})||created.empty()||created.size()>20||!std::all_of(created.begin(),created.end(),[](char c){return c>='0'&&c<='9';}))return {};
 return text;
}
int openLedger(bool create){
 struct stat st{};FD parent(open("/var/lib",O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));if(parent.fd<0||fstat(parent.fd,&st)||st.st_uid!=0||(st.st_mode&0022)){errno=EPERM;return -1;}
 if(create&&mkdirat(parent.fd,ledgerName,0700)&&errno!=EEXIST)return -1;
 int d=openat(parent.fd,ledgerName,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);if(d<0)return -1;
 if(!privateLedger(d)||(create&&fsync(parent.fd))){close(d);errno=EPERM;return -1;}return d;
}
int lockSystemBackup(){
 struct stat s{};if(getuid()!=0||geteuid()!=0||lstat("/run",&s)||!S_ISDIR(s.st_mode)||s.st_uid!=0||(s.st_mode&0022))return -1;
 FD lock(open("/run/syspulse-system-backup.lock",O_CREAT|O_RDWR|O_NOFOLLOW|O_CLOEXEC,0600));
 if(lock.fd<0||fstat(lock.fd,&s)||!S_ISREG(s.st_mode)||s.st_uid!=0||s.st_nlink!=1||(s.st_mode&0777)!=0600||flock(lock.fd,LOCK_EX|LOCK_NB))return -1;
 auto fd=lock.fd;lock.fd=-1;return fd;
}
}
CriticalHold criticalHoldAt(int d){
 if(!privateLedger(d))return {};
 struct stat s{};if(fstatat(d,activeName,&s,AT_SYMLINK_NOFOLLOW))return errno==ENOENT?CriticalHold{CriticalHoldState::Clear,{},{}}:CriticalHold{};
 auto text=ledgerText(d,activeName);if(!text||text->size()!=33||text->back()!='\n'||!validToken(std::string_view(*text).substr(0,32)))return {};
 auto token=text->substr(0,32);auto receipt=snapshotText(d,token);if(!receipt)return {};
 return {CriticalHoldState::Pending,token,*receipt};
}
bool beginCriticalHoldAt(int d,std::string_view token){
 if(criticalHoldAt(d).state!=CriticalHoldState::Clear||!snapshotText(d,token))return false;
 struct stat prior{};for(auto prefix:{"command-exited-zero-","operator-reviewed-"}){auto name=std::string(prefix)+std::string(token);if(!fstatat(d,name.c_str(),&prior,AT_SYMLINK_NOFOLLOW)||errno!=ENOENT)return false;}
 // O_EXCL prevents overwrite; incomplete writes remain an unsafe hold.
 FD f(openat(d,activeName,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600));if(f.fd<0)return false;
 const auto text=std::string(token)+"\n";size_t pos=0;while(pos<text.size()){auto n=write(f.fd,text.data()+pos,text.size()-pos);if(n<0&&errno==EINTR)continue;if(n<=0)return false;pos+=static_cast<size_t>(n);}
 return !fsync(f.fd)&&!fsync(d);
}
bool closeCriticalHoldAt(int d,std::string_view token,bool reviewed){
 auto hold=criticalHoldAt(d);if(hold.state!=CriticalHoldState::Pending||hold.token!=token)return false;
 const auto target=std::string(reviewed?"operator-reviewed-":"command-exited-zero-")+hold.token;
 return !syscall(SYS_renameat2,d,activeName,d,target.c_str(),RENAME_NOREPLACE)&&!fsync(d);
}
bool verifyPackageRecovery(const SnapshotRunner& run,const std::function<bool()>& stable){
 if(!stable())return false;
 const auto audit=run({"--audit"});
 if(audit.code||audit.truncated||!audit.output.empty()||!stable())return false;
 const auto deps=run({"-s","-o","Debug::NoLocking=true","check"});
 if(deps.code||deps.truncated||deps.output.empty()||deps.output.size()>65536||deps.output.find('\0')!=deps.output.npos)return false;
 std::istringstream lines(deps.output);std::string line;bool progress=false;
 while(std::getline(lines,line)){
  if(line=="Reading package lists...")progress=true;
  if(line.rfind("E:",0)==0||line.rfind("W:",0)==0||line.rfind("N:",0)==0||line.rfind("Err:",0)==0)return false;
 }
 return progress&&stable();
}
namespace {
bool actualPackageRecovery(){
 struct stat initial{};constexpr char status[]="/var/lib/dpkg/status";
 if(lstat(status,&initial)||!S_ISREG(initial.st_mode)||initial.st_uid!=0||(initial.st_mode&0022)||initial.st_nlink!=1)return false;
 auto stable=[&](){struct stat now{};return !lstat(status,&now)&&identical(initial,now)&&nativePackageLockFree("/var/lib/dpkg/lock",0)&&nativePackageLockFree("/var/lib/dpkg/lock-frontend",0);};
 return verifyPackageRecovery(packageCheck,stable);
}
}
bool verifyCriticalRecovery(const CriticalHold& hold,const SnapshotRunner& snapshotRun,const std::function<bool(std::string_view)>& mediaReady,const std::function<bool()>& packageReady){
 if(hold.state!=CriticalHoldState::Pending||!validToken(hold.token))return false;
 std::istringstream in(hold.snapshotReceipt);std::vector<std::string> lines;std::string line;while(std::getline(in,line))lines.push_back(line);
 if(lines.size()!=8||lines[0]!="SYSPULSE_SNAPSHOT_V1"||lines[1]!="status=prechange-only"||lines[2]!="provider=timeshift-rsync"||lines[3].rfind("uuid=",0)||lines[4].rfind("snapshot=",0)||lines[5].rfind("purpose=",0)||lines[6].rfind("created=",0)||lines[7]!="restore-qualified=no")return false;
 const auto uuid=lines[3].substr(5),id=lines[4].substr(9),purpose=lines[5].substr(8);
 const bool package=purpose=="repair"||purpose=="upgrade"||purpose=="autonomous-repair"||purpose=="configure-packages"||purpose=="native-update"||purpose=="native-rollback"||purpose=="self-uninstall";
 if((!package&&purpose!="trim")||!uuidOk(uuid)||!nameOk(id)||!mediaReady(uuid))return false;
 const auto listing=snapshotRun({"--list","--snapshot-device",uuid});
 if(listing.code||listing.truncated||listedSnapshot(listing.output,"SysPulse-prechange-"+hold.token)!=id||!mediaReady(uuid))return false;
 return !package||packageReady();
}
namespace {
bool actualCriticalRecovery(const CriticalHold& hold){return verifyCriticalRecovery(hold,timeshift,[](std::string_view uuid){return configuredUuid()==uuid&&snapshotMediaReady(std::string(uuid));},actualPackageRecovery);}
}
int runPackageRecoveryHealth(std::ostream& out){
 if(getuid()!=0||geteuid()!=0){out<<"Administrator inspection required.\n";return 2;}
 const bool ok=actualPackageRecovery();out<<(ok?"PASS: dpkg audit empty; simulated APT dependency check passed; package lock/status checks stable. Not proof of complete system health.\n":"HOLD: package audit, dependency check or idle/stability evidence unavailable. No repair attempted.\n");return ok?0:4;
}
bool SystemSnapshotGuard::create(std::string_view purpose){
 if(getuid()!=0||geteuid()!=0||lockFd>=0)return false;
 lockFd=lockSystemBackup();if(lockFd<0)return false;
 auto uuid=configuredUuid();if(uuid.empty()||!adminTrustedExecutable("/usr/bin/timeshift")||!snapshotMediaReady(uuid))return false;
 ledgerFd_=openLedger(true);if(ledgerFd_<0)return false;
 if(purpose!="manual"&&criticalHoldAt(ledgerFd_).state!=CriticalHoldState::Clear){receipt="Unresolved critical mutation: administrator must inspect --critical-recovery-status before another change.";return false;}
 auto token=nonce();auto id=createReviewedSnapshot(uuid,token,timeshift);if(!id||configuredUuid()!=uuid||!snapshotMediaReady(uuid)||!persistSnapshotReceiptAt(ledgerFd_,uuid,*id,token,purpose))return false;
 token_=token;
 receipt="Timeshift restore point "+*id+" on UUID "+uuid+"; durable pre-change record /var/lib/"+ledgerName+"/snapshot-"+token+" (OS snapshot only; restore not tested).";return true;
}
bool SystemSnapshotGuard::beginMutation(){
 if(begun_||ledgerFd_<0||lockFd<0)return false;
 auto record=snapshotText(ledgerFd_,token_);
 if(!record||!verifyCriticalRecovery({CriticalHoldState::Pending,token_,*record},timeshift,[](std::string_view uuid){return configuredUuid()==uuid&&snapshotMediaReady(std::string(uuid));},[]{return true;})||!beginCriticalHoldAt(ledgerFd_,token_))return false;
 begun_=true;return true;
}
bool SystemSnapshotGuard::finishMutation(bool completed){if(!begun_)return false;if(!completed||!actualCriticalRecovery(criticalHoldAt(ledgerFd_)))return false;if(!closeCriticalHoldAt(ledgerFd_,token_,false))return false;begun_=false;return true;}
int runCriticalRecoveryStatus(std::ostream& out){
 if(getuid()!=0||geteuid()!=0){out<<"Administrator inspection required.\n";return 2;}
 FD d(openLedger(false));if(d.fd<0){if(errno==ENOENT){out<<"No critical recovery ledger.\n";return 0;}out<<"Unsafe or inaccessible recovery ledger; critical changes held.\n";return 4;}
 auto hold=criticalHoldAt(d.fd);if(hold.state==CriticalHoldState::Clear){out<<"No unresolved critical mutation recorded. This is not system-health proof.\n";return 0;}
 if(hold.state==CriticalHoldState::Unsafe){out<<"Unsafe or incomplete recovery record; manual administrator inspection required.\n";return 4;}
 out<<"Critical mutation unresolved. Token: "<<hold.token<<"\n"<<hold.snapshotReceipt<<"Inspect the package/service outcome and restore point before any further critical change. No automatic retry.\n";return 4;
}
int runCriticalRecoveryReview(std::string_view token,std::istream& in,std::ostream& out){
 if(getuid()!=0||geteuid()!=0||!validToken(token))return 2;
 FD lock(lockSystemBackup());if(lock.fd<0){out<<"Recovery lock unavailable.\n";return 4;}
 FD d(openLedger(false));auto hold=criticalHoldAt(d.fd);if(hold.state!=CriticalHoldState::Pending||hold.token!=token)return 4;
 if(!actualCriticalRecovery(hold)){out<<"HOLD: recorded restore point or independent recovery evidence unavailable. No acknowledgement archived.\n";return 4;}
 out<<hold.snapshotReceipt<<"Recorded snapshot and applicable package checks passed. Independently verify remaining recovery and that no prior mutation process remains active. This does not restore or verify complete system health. Type REVIEWED "<<token<<": "<<std::flush;
 const auto expected="REVIEWED "+std::string(token)+"\n";for(char c:expected)if(in.get()!=c)return 2;
 if(!actualCriticalRecovery(criticalHoldAt(d.fd))||!closeCriticalHoldAt(d.fd,token,true))return 4;
 out<<"Operator review archived; no system recovery performed.\n";return 0;
}
int runDirectoryBackup(const std::string& source,const std::string& workspace,bool restore,std::istream& in,std::ostream& out){struct stat s{},w{};if(!ordinary()||(restore&&!publishedBackup(source))||!dir(source,s,restore)||!dir(workspace,w,true)||inside(source,workspace)||inside(workspace,source)){out<<"REFUSED: select distinct, owned canonical directories; destination must be mode 0700.\n";return 2;}auto token=restore?"RESTORE COPY\n":"BACKUP TREE\n";out<<(restore?"Restore verified backup to NEW directory. No live overwrite. ":"Back up regular files and directories; no links, special files, ACL or xattr coverage. ")<<source<<" -> "<<workspace<<". Type "<<token<<std::flush;for(char c:std::string_view(token))if(in.get()!=c){out<<"Cancelled.\n";return 2;}struct stat now{},nw{};if(!dir(source,now,restore)||!sameDir(s,now)||!dir(workspace,nw,true)||!sameDir(w,nw))return 2;std::string receipt;auto expected=restore?readManifest(source+"/manifest"):std::nullopt;if(restore&&!expected){out<<"REFUSED: missing or invalid manifest.\n";return 2;}const auto tag=nonce();if(tag.empty()||!copyTree(restore?source+"/payload":source,workspace,(restore?"restored-":"backup-")+tag,{},expected,receipt)){out<<"Backup/restore not verified; pending work, if any, retained. No live overwrite.\n";return 4;}out<<"Verified durable copy: "<<receipt<<"\nSHA256 manifest and source/target read-back match. No live overwrite.\n";return 0;}
bool backupApplicationState(std::string& receipt){if(!ordinary())return false;struct passwd p{},*pw=nullptr;std::array<char,16384> buf{};if(getpwuid_r(getuid(),&p,buf.data(),buf.size(),&pw)||!pw||!pw->pw_dir)return false;std::string home=pw->pw_dir;struct stat st{};if(!dir(home,st,false))return false;const std::string root=home+"/.syspulse-backups";if(mkdir(root.c_str(),0700)&&errno!=EEXIST)return false;if(!dir(root,st,true))return false;const std::vector<std::string> names{".syspulse-native-appearance",".syspulse-native-scale",".syspulse-native-auto-update",".syspulse-native-history",".syspulse-native-receipts",".syspulse-audio-recovery-v1",".syspulse-keyboard-recovery-v1",".syspulse-package-recovery-v1",".syspulse-pointer-recovery-v1",".syspulse-theme-recovery-v1",".syspulse-storage-hold-v1"};auto id=nonce();return !id.empty()&&copyTree(home,root,"app-"+id,names,{},receipt);}
int runAppPreferenceRestore(const std::string& snapshot,bool scale,std::istream& in,std::ostream& out){
 if(!ordinary())return 2;
 struct passwd p{},*pw=nullptr;std::array<char,16384> buf{};if(getpwuid_r(getuid(),&p,buf.data(),buf.size(),&pw)||!pw||!pw->pw_dir)return 2;
 const std::string home=pw->pw_dir,root=home+"/.syspulse-backups",name=scale?".syspulse-native-scale":".syspulse-native-appearance";
 struct stat h{},b{},r{};if(!dir(home,h,false)||!dir(root,r,true)||fs::path(snapshot).parent_path()!=root||fs::path(snapshot).filename().string().rfind("app-",0)!=0||!publishedBackup(snapshot)||!dir(snapshot,b,true)){out<<"REFUSED: select a published app backup in the registered home.\n";return 2;}
 const auto expected=readManifest(snapshot+"/manifest");auto entries=inventory(snapshot+"/payload");if(!expected||!entries||manifest(*entries)!=*expected){out<<"REFUSED: backup integrity mismatch.\n";return 2;}
 auto entry=std::find_if(entries->begin(),entries->end(),[&](const Entry& e){return e.rel==name;});
 if(entry==entries->end()||!S_ISREG(entry->st.st_mode)||(entry->st.st_mode&07777)!=0600||entry->st.st_size>64){out<<"REFUSED: selected preference absent or unsafe.\n";return 2;}
 auto value=readManifest(snapshot+"/payload/"+name);if(!value||!(scale?parseScalePreference(*value).has_value():parseAppearance(*value).has_value())||hashFile(snapshot+"/payload/"+name,entry->st)!=entry->hash){out<<"REFUSED: invalid preference format.\n";return 2;}
 FD hfd(open(home.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));struct stat current{};if(hfd.fd<0||fstat(hfd.fd,&current)||!sameDir(h,current))return 2;
 FD lock(lockPreferenceWrites(hfd.fd));if(lock.fd<0){out<<"REFUSED: preference writer busy.\n";return 2;}
 struct stat before{};bool exists=fstatat(hfd.fd,name.c_str(),&before,AT_SYMLINK_NOFOLLOW)==0;if(!exists&&errno!=ENOENT)return 2;
 if(exists&&(!S_ISREG(before.st_mode)||before.st_uid!=getuid()||before.st_nlink!=1||(before.st_mode&07777)!=0600||before.st_size>64))return 2;
 auto unchanged=[&](){struct stat now{};const bool found=fstatat(hfd.fd,name.c_str(),&now,AT_SYMLINK_NOFOLLOW)==0;return exists?found&&identical(before,now):!found&&errno==ENOENT;};
 out<<"Restore only "<<(scale?"display scale":"appearance")<<" from "<<snapshot<<". Saved value: "<<*value<<"No update consent, history or repair journals restored. A fresh app backup is mandatory. Restart SysPulse to load the recovered preference. Type RESTORE PREFERENCE: "<<std::flush;
 for(char c:std::string_view("RESTORE PREFERENCE\n"))if(in.get()!=c){out<<"Cancelled.\n";return 2;}
 std::string receipt;if(!unchanged()||!backupApplicationState(receipt)||!unchanged()){out<<"REFUSED: live state changed or mandatory backup failed.\n";return 4;}
 auto fresh=inventory(snapshot+"/payload");if(!fresh||manifest(*fresh)!=*expected||readManifest(snapshot+"/manifest")!=expected||readManifest(snapshot+"/payload/"+name)!=value||!unchanged())return 4;
 if(!private_preferences::publish(hfd.fd,name.c_str(),*value,exists?&before:nullptr)||readManifest(home+"/"+name)!=value){out<<"Outcome uncertain; inspect pre-change backup "<<receipt<<". No automatic replay.\n";return 4;}
 out<<"Verified preference restored. Pre-change app backup: "<<receipt<<". Restart SysPulse.\n";return 0;
}
int runSystemBackupReadiness(std::ostream& out){
 if(!adminTrustedExecutable("/usr/bin/timeshift")){out<<"NOT READY: trusted Timeshift executable unavailable. No changes made.\n";return 4;}
 if(getuid()!=0||geteuid()!=0){out<<"NOT VERIFIED: run this read-only check as an administrator to inspect the root-owned configuration. No changes made.\n";return 4;}
 auto uuid=configuredUuid();if(uuid.empty()){out<<"NOT READY: supported root-owned Timeshift RSYNC configuration unavailable. No changes made.\n";return 4;}
 if(!snapshotMediaReady(uuid)){out<<"NOT READY: snapshot device overlaps a protected disk or its underlying block topology is unknown. Use an independently backed Linux filesystem. No changes made.\n";return 4;}
 out<<"PREFLIGHT PASSED: distinct kernel-visible backing disks. Snapshot capacity, actual creation, physical-media independence and restoration are not qualified by this check. No changes made.\n";return 0;
}
int runSystemSnapshot(std::istream& in,std::ostream& out){out<<"Create an on-demand OS restore point using a Timeshift device on distinct kernel-visible backing disks. Personal data and disk layout are not included. Type CREATE SNAPSHOT: "<<std::flush;for(char c:std::string_view("CREATE SNAPSHOT\n"))if(in.get()!=c)return 2;AdminSession session;auto r=session.execute({Operation::CreateSystemSnapshot,{}});out<<r.output<<'\n';return r.code;}
}
