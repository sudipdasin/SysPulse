// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/offline_tree.hpp"
#include "syspulse/native/admin_session.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cerrno>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <vector>
#include <fcntl.h>
#include <linux/fs.h>
#include <openssl/evp.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <sys/xattr.h>
#include <unistd.h>
namespace syspulse::native {
namespace fs=std::filesystem;
namespace {
constexpr const char* base="/var/lib/syspulse-offline-recovery";
constexpr uint64_t cap=128ULL*1024*1024*1024;
constexpr size_t countCap=200000;
struct Fd{int n;~Fd(){if(n>=0)close(n);}explicit Fd(int fd):n(fd){}Fd(const Fd&)=delete;};
std::string hex(const unsigned char* p,size_t n){std::string s;while(n--){unsigned c=*p++;s+="0123456789abcdef"[c>>4];s+="0123456789abcdef"[c&15];}return s;}
bool digestOk(const std::string& s){return s.size()==64&&s.find_first_not_of("0123456789abcdef")==s.npos;}
bool tagOk(const std::string& s){return !s.empty()&&s.size()<=64&&s.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_")==s.npos;}
bool archiveOk(const std::string& s){return s.size()==39&&s.rfind("backup-",0)==0&&s.substr(7).find_first_not_of("0123456789abcdef")==s.npos;}
std::string token(){unsigned char b[16];return getrandom(b,sizeof b,0)==sizeof b?hex(b,sizeof b):std::string{};}
bool privateDir(const std::string& p){struct stat s{};std::error_code ec;return fs::canonical(p,ec)==p&&!ec&&!lstat(p.c_str(),&s)&&S_ISDIR(s.st_mode)&&s.st_uid==0&&(s.st_mode&07777)==0700;}
bool trustedParent(const char* p){struct stat s{};return !lstat(p,&s)&&S_ISDIR(s.st_mode)&&s.st_uid==0&&!(s.st_mode&0022);}
bool workspaceOk(const std::string& p){return trustedParent("/var")&&trustedParent("/var/lib")&&getuid()==0&&geteuid()==0&&getgid()==getegid()&&fs::path(p).parent_path()==base&&tagOk(fs::path(p).filename().string())&&privateDir(base)&&privateDir(p);}
bool same(const struct stat& a,const struct stat& b){return a.st_dev==b.st_dev&&a.st_ino==b.st_ino&&a.st_mode==b.st_mode&&a.st_uid==b.st_uid&&a.st_gid==b.st_gid&&a.st_nlink==b.st_nlink&&a.st_size==b.st_size&&a.st_mtim.tv_sec==b.st_mtim.tv_sec&&a.st_mtim.tv_nsec==b.st_mtim.tv_nsec&&a.st_ctim.tv_sec==b.st_ctim.tv_sec&&a.st_ctim.tv_nsec==b.st_ctim.tv_nsec;}
std::string unescapeMount(std::string s){std::string out;for(size_t i=0;i<s.size();++i){if(s[i]=='\\'&&i+3<s.size()&&s[i+1]>='0'&&s[i+1]<='7'&&s[i+2]>='0'&&s[i+2]<='7'&&s[i+3]>='0'&&s[i+3]<='7'){out+=static_cast<char>((s[i+1]-'0')*64+(s[i+2]-'0')*8+s[i+3]-'0');i+=3;}else out+=s[i];}return out;}
bool mountsSafe(const std::string& root,bool readOnly){std::ifstream in("/proc/self/mountinfo");std::string line;size_t count=0;if(!in)return false;while(std::getline(in,line)){if(++count>100000||line.size()>65536)return false;std::istringstream row(line);std::string a,b,c,d,m,o;if(!(row>>a>>b>>c>>d>>m>>o))return false;m=unescapeMount(m);if(m.rfind(root+"/",0)==0)return false;if(m==root&&(!readOnly||(","+o+",").find(",ro,")==std::string::npos))return false;}return in.eof();}
struct Digest{std::unique_ptr<EVP_MD_CTX,decltype(&EVP_MD_CTX_free)> ctx{EVP_MD_CTX_new(),EVP_MD_CTX_free};bool ok=ctx&&EVP_DigestInit_ex(ctx.get(),EVP_sha256(),nullptr)==1;void raw(const void* p,size_t n){ok=ok&&EVP_DigestUpdate(ctx.get(),p,n)==1;}void field(const std::string& s){auto n=std::to_string(s.size())+":";raw(n.data(),n.size());raw(s.data(),s.size());}std::string finish(){unsigned char b[32];unsigned n=0;return ok&&EVP_DigestFinal_ex(ctx.get(),b,&n)==1&&n==32?hex(b,n):std::string{};}};
bool attrs(Digest& d,const fs::path& p){ssize_t n=llistxattr(p.c_str(),nullptr,0);if(n<0||n>65536)return false;std::vector<char> buf(static_cast<size_t>(n));if(n&&llistxattr(p.c_str(),buf.data(),buf.size())!=n)return false;std::vector<std::string> names;for(size_t i=0;i<buf.size();){auto end=std::find(buf.begin()+i,buf.end(),'\0');if(end==buf.end()||end==buf.begin()+i)return false;names.emplace_back(buf.begin()+i,end);i=static_cast<size_t>(end-buf.begin())+1;}std::sort(names.begin(),names.end());d.field(std::to_string(names.size()));for(const auto& name:names){auto len=lgetxattr(p.c_str(),name.c_str(),nullptr,0);if(len<0||len>65536)return false;std::string val(static_cast<size_t>(len),'\0');if(lgetxattr(p.c_str(),name.c_str(),val.data(),val.size())!=len)return false;d.field(name);d.field(val);}return d.ok;}
struct Inventory{std::string hash;uint64_t bytes{};};
Inventory inventory(const std::string& root,bool allowReadOnlyMount){std::error_code ec;struct stat rootStat{};if(fs::canonical(root,ec)!=root||ec||lstat(root.c_str(),&rootStat)||!S_ISDIR(rootStat.st_mode)||!mountsSafe(root,allowReadOnlyMount))return {};std::vector<fs::path> paths{root};size_t pathBytes=root.size();for(fs::recursive_directory_iterator i(root,ec),end;!ec&&i!=end;i.increment(ec)){if(paths.size()>=countCap||i->path().native().size()>4096||i->path().native().size()>64*1024*1024-pathBytes)return {};pathBytes+=i->path().native().size();paths.push_back(i->path());}if(ec)return {};std::sort(paths.begin(),paths.end());Digest d;d.field("SYSPULSE_OFFLINE_TREE_V1");uint64_t bytes=0;struct Link{std::string first;uint64_t count{},expected{};};std::map<std::pair<dev_t,ino_t>,Link> links;
 for(const auto& p:paths){struct stat s{},end{};if(lstat(p.c_str(),&s)||s.st_dev!=rootStat.st_dev||(!S_ISDIR(s.st_mode)&&!S_ISREG(s.st_mode)&&!S_ISLNK(s.st_mode)))return {};auto rel=p==root?std::string("."):p.lexically_relative(root).string();if(rel.size()>4096)return {};d.field(rel);d.field(std::to_string(s.st_mode));d.field(std::to_string(s.st_uid));d.field(std::to_string(s.st_gid));d.field(std::to_string(s.st_mtim.tv_sec));d.field(std::to_string(s.st_mtim.tv_nsec));if(!attrs(d,p))return {};
  if(S_ISREG(s.st_mode)){if(s.st_size<0||static_cast<uint64_t>(s.st_size)>cap-bytes)return {};bytes+=s.st_size;auto& link=links[{s.st_dev,s.st_ino}];if(!link.count){link.first=rel;link.expected=s.st_nlink;}++link.count;if(link.expected!=static_cast<uint64_t>(s.st_nlink))return {};d.field(link.first);d.field(std::to_string(s.st_size));Fd f(open(p.c_str(),O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK));struct stat opened{};if(f.n<0||fstat(f.n,&opened)||!same(s,opened))return {};std::array<char,65536> buf{};uint64_t total=0;while(true){auto n=read(f.n,buf.data(),buf.size());if(n<0&&errno==EINTR)continue;if(n<0)return {};if(!n)break;total+=n;if(total>static_cast<uint64_t>(s.st_size))return {};d.raw(buf.data(),static_cast<size_t>(n));}if(total!=static_cast<uint64_t>(s.st_size)||fstat(f.n,&end)||!same(s,end))return {};}
  else if(S_ISLNK(s.st_mode)){if(s.st_nlink!=1)return {};std::array<char,4097> buf{};auto n=readlink(p.c_str(),buf.data(),buf.size());if(n<0||n>=static_cast<ssize_t>(buf.size()))return {};d.field(std::string(buf.data(),static_cast<size_t>(n)));}
  if(lstat(p.c_str(),&end)||!same(s,end)||!d.ok)return {};
 }for(auto& item:links)if(item.second.count!=item.second.expected)return {};if(!mountsSafe(root,allowReadOnlyMount))return {};return {d.finish(),bytes};}
bool receipt(const std::string& path,const std::string& digest,uint64_t bytes,bool restore){Fd f(open(path.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600));if(f.n<0)return false;const auto text=std::string("SYSPULSE_OFFLINE_TREE_V1\nkind=")+(restore?"restored":"backup")+"\nsha256="+digest+"\nlogical_bytes="+std::to_string(bytes)+"\ncoverage=regular files, directories, links, numeric ownership, mode, mtime, xattrs and ACLs; not disk layout or boot qualification\n";size_t pos=0;while(pos<text.size()){auto n=write(f.n,text.data()+pos,text.size()-pos);if(n<0&&errno==EINTR)continue;if(n<=0)return false;pos+=n;}return fsync(f.n)==0;}
bool copy(const std::string& src,const std::string& dst){constexpr char exe[]="/usr/bin/rsync";if(!adminTrustedExecutable(exe))return false;std::vector<std::string> args{exe,"-aHAXS","--numeric-ids","--one-file-system","--no-devices","--no-specials","--modify-window=-1","--",src+"/",dst+"/"};std::vector<char*> argv;for(auto& a:args)argv.push_back(a.data());argv.push_back(nullptr);char path[]="PATH=/usr/bin:/bin",lc[]="LC_ALL=C",home[]="HOME=/root";char* env[]{path,lc,home,nullptr};auto pid=fork();if(pid<0)return false;if(!pid){if(setpgid(0,0)||chdir("/"))_exit(126);umask(0077);int fd=open("/dev/null",O_RDWR);if(fd<0||dup2(fd,0)<0||dup2(fd,1)<0||dup2(fd,2)<0)_exit(126);if(fd>2)close(fd);execve(exe,argv.data(),env);_exit(127);}setpgid(pid,pid);const auto end=std::chrono::steady_clock::now()+std::chrono::minutes(30);int status=0;while(std::chrono::steady_clock::now()<end){auto w=waitpid(pid,&status,WNOHANG);if(w==pid)return WIFEXITED(status)&&WEXITSTATUS(status)==0;if(w<0&&errno!=EINTR)return false;usleep(20000);}kill(-pid,SIGKILL);while(waitpid(pid,&status,0)<0&&errno==EINTR){}return false;}
}
int runOfflineTreeArchive(const std::string& workspace,const std::string& archive,const std::string& expected,std::istream& in,std::ostream& out){const bool restore=!archive.empty();if(!workspaceOk(workspace)||(restore?(!archiveOk(archive)||!digestOk(expected)||!privateDir(workspace+"/"+archive)):!expected.empty())){out<<"REFUSED: root-only private workspace under /var/lib/syspulse-offline-recovery; restore requires independent SHA256.\n";return 2;}
 Fd w(open(workspace.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));struct stat locked{};if(w.n<0||fstat(w.n,&locked)||flock(w.n,LOCK_EX|LOCK_NB))return 2;
 auto unchanged=[&](){struct stat current{};return workspaceOk(workspace)&&!lstat(workspace.c_str(),&current)&&current.st_dev==locked.st_dev&&current.st_ino==locked.st_ino;};
 const auto source=restore?workspace+"/"+archive+"/payload":workspace+"/source";const auto before=inventory(source,!restore);if(before.hash.empty()||(restore&&before.hash!=expected)){out<<"REFUSED: unsafe or altered offline tree; no devices, nested mounts, sockets, FIFOs or external hard links.\n";return 2;}
 struct statvfs space{};if(fstatvfs(w.n,&space)||space.f_frsize==0||before.bytes/space.f_frsize+1+64*1024*1024/space.f_frsize>space.f_bavail){out<<"REFUSED: insufficient free space.\n";return 2;}
 out<<(restore?"Restore into a NEW private staged tree. ":"Back up a quiescent OFFLINE OS tree. ")<<source<<"\nTree SHA256: "<<before.hash<<"\nNo live-root overwrite, device imaging or bootloader restoration. Retain digest independently. Type "<<(restore?"RESTORE OFFLINE TREE":"BACKUP OFFLINE TREE")<<": "<<std::flush;
 const std::string consent=restore?"RESTORE OFFLINE TREE\n":"BACKUP OFFLINE TREE\n";for(char c:consent)if(in.get()!=c)return 2;
 if(!unchanged()||inventory(source,!restore).hash!=before.hash)return 4;
 auto id=token();if(id.empty())return 4;auto stage=".pending-"+id,final=(restore?"restored-":"backup-")+id;const auto tmp=workspace+"/"+stage,payload=tmp+"/payload";
 if(mkdirat(w.n,stage.c_str(),0700)||mkdir(payload.c_str(),0700)||!copy(source,payload)||inventory(source,!restore).hash!=before.hash||inventory(payload,false).hash!=before.hash||!unchanged()||!receipt(tmp+"/receipt",before.hash,before.bytes,restore)){out<<"Unverified; unpublished staging retained for inspection.\n";return 4;}
 Fd p(open(payload.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));if(p.n<0||syncfs(p.n)||!unchanged()||syscall(SYS_renameat2,w.n,stage.c_str(),w.n,final.c_str(),RENAME_NOREPLACE)||fsync(w.n)){out<<"Publication or durability uncertain; inspect workspace.\n";return 4;}
 out<<"Verified staged tree: "<<workspace<<"/"<<final<<"\nTree SHA256: "<<before.hash<<"\nOwner/group, permissions, nanosecond mtime, links, extended attributes and contents verified. No boot or live restore claim.\n";return 0;}

namespace {
bool transactionOk(const std::string& name){return name.size()==41&&name.rfind("rollback-",0)==0&&name.substr(9).find_first_not_of("0123456789abcdef")==name.npos;}
std::string intentText(const std::string& before,const std::string& after,bool v2=true){return std::string(v2?"SYSPULSE_OFFLINE_EXCHANGE_V2\n":"SYSPULSE_OFFLINE_EXCHANGE_V1\n")+"before="+before+"\nafter="+after+"\n";}
bool writeIntent(int fd,const std::string& text,const char* name="intent"){Fd f(openat(fd,name,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600));if(f.n<0)return false;size_t pos=0;while(pos<text.size()){const auto n=write(f.n,text.data()+pos,text.size()-pos);if(n<0&&errno==EINTR)continue;if(n<=0)return false;pos+=static_cast<size_t>(n);}return fsync(f.n)==0&&fsync(fd)==0;}
bool readIntent(int fd,const std::string& expected,const char* name="intent"){Fd f(openat(fd,name,O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK));struct stat s{};if(f.n<0||fstat(f.n,&s)||!S_ISREG(s.st_mode)||s.st_uid!=0||s.st_nlink!=1||(s.st_mode&07777)!=0600||s.st_size!=static_cast<off_t>(expected.size()))return false;std::string value(expected.size(),'\0');size_t pos=0;while(pos<value.size()){auto n=read(f.n,value.data()+pos,value.size()-pos);if(n<0&&errno==EINTR)continue;if(n<=0)return false;pos+=static_cast<size_t>(n);}char extra;return read(f.n,&extra,1)==0&&value==expected;}
bool absent(int fd,const char* name){struct stat s{};return fstatat(fd,name,&s,AT_SYMLINK_NOFOLLOW)!=0&&errno==ENOENT;}
constexpr const char* undoMarker="SYSPULSE_OFFLINE_UNDO_V2\n";
bool pathMatches(int fd,const std::string& path){struct stat a{},b{};return !fstat(fd,&a)&&!lstat(path.c_str(),&b)&&S_ISDIR(b.st_mode)&&a.st_dev==b.st_dev&&a.st_ino==b.st_ino;}
bool confirm(std::istream& in,const std::string& phrase){for(char c:phrase+"\n")if(in.get()!=c)return false;return true;}
int exchangeTrees(int w,int t,const std::string& workspace,const std::string& tx,const std::string& current,const std::string& replacement,std::ostream& out){
 const auto source=workspace+"/source",payload=tx+"/payload";
 Fd a(open(source.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC)),b(open(payload.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));struct stat wa{},ta{},sa{},sb{};
 if(a.n<0||b.n<0||fstat(w,&wa)||fstat(t,&ta)||fstat(a.n,&sa)||fstat(b.n,&sb)||wa.st_dev!=ta.st_dev||wa.st_dev!=sa.st_dev||wa.st_dev!=sb.st_dev||!pathMatches(w,workspace)||!pathMatches(t,tx)||!pathMatches(a.n,source)||!pathMatches(b.n,payload)||!mountsSafe(source,false)||!mountsSafe(payload,false)||syncfs(a.n)||fsync(t)||fsync(w)||inventory(source,false).hash!=current||inventory(payload,false).hash!=replacement||!pathMatches(a.n,source)||!pathMatches(b.n,payload)){
  out<<"REFUSED: offline tree identity, contents, mount state or durability changed. No exchange attempted.\n";return 4;
 }
 if(syscall(SYS_renameat2,w,"source",t,"payload",RENAME_EXCHANGE)){out<<"Exchange not completed; inspect the transaction before any retry.\n";return 4;}
 if(fsync(t)||fsync(w)||syncfs(a.n)||inventory(source,false).hash!=replacement||inventory(payload,false).hash!=current||!pathMatches(b.n,source)||!pathMatches(a.n,payload)){out<<"UNCERTAIN: exchange attempted; inspect both trees using the independently retained hashes. Do not retry automatically.\n";return 4;}
 out<<"Verified offline exchange complete. Previous tree preserved in "<<tx<<"/payload\nActive SHA256: "<<replacement<<"\nPreserved SHA256: "<<current<<"\nNot a live-root or physical disk restore.\n";return 0;
}
}
int runOfflineTreeRollback(const std::string& workspace,const std::string& archive,const std::string& expected,std::istream& in,std::ostream& out){
 if(!workspaceOk(workspace)||!archiveOk(archive)||!digestOk(expected)||!privateDir(workspace+"/"+archive)){out<<"REFUSED: root-only private offline workspace and independent backup digest required.\n";return 2;}
 Fd w(open(workspace.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));if(w.n<0||flock(w.n,LOCK_EX|LOCK_NB))return 2;
 const auto source=workspace+"/source",backup=workspace+"/"+archive+"/payload";const auto before=inventory(source,false),after=inventory(backup,false);
 if(before.hash.empty()||after.hash!=expected||before.hash==after.hash){out<<"REFUSED: mounted, unsafe, altered, or already identical tree.\n";return 2;}
 struct statvfs space{};if(fstatvfs(w.n,&space)||!space.f_frsize||(before.bytes+after.bytes)/space.f_frsize+2+64*1024*1024/space.f_frsize>space.f_bavail){out<<"REFUSED: insufficient staging space.\n";return 2;}
 const auto id=token();if(id.empty())return 4;const auto name="rollback-"+id,tx=workspace+"/"+name,payload=tx+"/payload",prechange=tx+"/prechange";
 out<<"Transaction: "<<name<<"\nBefore SHA256: "<<before.hash<<"\nAfter SHA256: "<<after.hash<<"\nRetain these hashes independently. Replace only the unmounted staged source tree; a verified pre-change copy and the original tree will be retained on the same filesystem, NOT as independent disaster media. Type APPLY OFFLINE ROLLBACK: "<<std::flush;
 if(!confirm(in,"APPLY OFFLINE ROLLBACK"))return 2;
 if(!workspaceOk(workspace)||!pathMatches(w.n,workspace)||inventory(source,false).hash!=before.hash||inventory(backup,false).hash!=after.hash)return 4;
 if(mkdirat(w.n,name.c_str(),0700))return 4;
 Fd t(openat(w.n,name.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));if(t.n<0||!privateDir(tx)||mkdirat(t.n,"payload",0700)||mkdirat(t.n,"prechange",0700)||!copy(source,prechange)||inventory(prechange,false).hash!=before.hash||!copy(backup,payload)||inventory(backup,false).hash!=after.hash||inventory(payload,false).hash!=after.hash||inventory(source,false).hash!=before.hash||inventory(prechange,false).hash!=before.hash||!writeIntent(t.n,intentText(before.hash,after.hash))){out<<"Unverified staging retained; no exchange attempted.\n";return 4;}
 if(inventory(prechange,false).hash!=before.hash)return 4;
 return exchangeTrees(w.n,t.n,workspace,tx,before.hash,after.hash,out);
}
int runOfflineTreeRollbackState(const std::string& workspace,const std::string& transaction,const std::string& before,const std::string& after,OfflineRollbackAction action,std::istream& in,std::ostream& out){
 const auto tx=workspace+"/"+transaction;if(!workspaceOk(workspace)||!transactionOk(transaction)||!digestOk(before)||!digestOk(after)||before==after||!privateDir(tx))return 2;
 Fd w(open(workspace.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));if(w.n<0||flock(w.n,LOCK_EX|LOCK_NB))return 2;Fd t(openat(w.n,transaction.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));if(t.n<0||!pathMatches(w.n,workspace)||!pathMatches(t.n,tx))return 2;
 const bool v2=readIntent(t.n,intentText(before,after));if(!v2&&!readIntent(t.n,intentText(before,after,false)))return 2;
 const bool noUndo=absent(t.n,"undo-attempt"),undoRecorded=readIntent(t.n,undoMarker,"undo-attempt");
 if(v2&&!noUndo&&!undoRecorded){out<<"UNCERTAIN: invalid undo record. No mutation.\n";return 4;}
 if(inventory(tx+"/prechange",false).hash!=before){out<<"UNCERTAIN: pre-change copy missing or altered. No mutation.\n";return 4;}
 const auto active=inventory(workspace+"/source",false).hash,held=inventory(tx+"/payload",false).hash;
 if(active==before&&held==after){
  out<<"ORIGINAL ACTIVE; verified replacement held. No automatic replay.\n";
  if(action==OfflineRollbackAction::Inspect){out<<(v2?(noUndo?"Prepared apply may be explicitly resumed.\n":"Undo recorded; replay refused.\n"):"Legacy transaction; resume unavailable.\n");return 0;}
  if(action!=OfflineRollbackAction::Resume||!v2||!noUndo)return 2;
  out<<"Type RESUME OFFLINE ROLLBACK: "<<std::flush;if(!confirm(in,"RESUME OFFLINE ROLLBACK"))return 2;
  if(!pathMatches(w.n,workspace)||!pathMatches(t.n,tx)||!readIntent(t.n,intentText(before,after))||!absent(t.n,"undo-attempt")||inventory(tx+"/prechange",false).hash!=before)return 4;
  return exchangeTrees(w.n,t.n,workspace,tx,before,after,out);
 }
 if(active!=after||held!=before){out<<"UNCERTAIN: tree digests do not match transaction. No mutation.\n";return 4;}
 out<<"RESTORED ACTIVE; verified original held.\n";if(action==OfflineRollbackAction::Inspect)return 0;if(action!=OfflineRollbackAction::Undo)return 2;
 out<<"Type UNDO OFFLINE ROLLBACK: "<<std::flush;if(!confirm(in,"UNDO OFFLINE ROLLBACK"))return 2;
 if(!pathMatches(w.n,workspace)||!pathMatches(t.n,tx)||!readIntent(t.n,intentText(before,after,v2))||inventory(tx+"/prechange",false).hash!=before||inventory(workspace+"/source",false).hash!=after||inventory(tx+"/payload",false).hash!=before)return 4;
 // Publish an irreversible undo-attempt record before the exchange. An interrupted
 // undo may be explicitly retried only while the restored tree remains active.
 if(v2){if(absent(t.n,"undo-attempt")){if(!writeIntent(t.n,undoMarker,"undo-attempt"))return 4;}else if(!readIntent(t.n,undoMarker,"undo-attempt"))return 4;if(fsync(t.n)||fsync(w.n))return 4;}
 return exchangeTrees(w.n,t.n,workspace,tx,after,before,out);
}
}
