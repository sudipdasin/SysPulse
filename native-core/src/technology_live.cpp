// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/technology_live.hpp"
#include "syspulse/native/technology_qualification.hpp"
#include "syspulse/native/technology_evidence.hpp"
#include "syspulse/native/admin_session.hpp"
#include "syspulse/native/archive_admission.hpp"
#include "technology_fixture_capture.hpp"
#include "evidence_file.hpp"
#include <algorithm>
#include <map>
#include <openssl/evp.h>
#include <fcntl.h>
#include <dirent.h>
#include <cerrno>
#include <limits>
#include <filesystem>
#include <json-c/json.h>
#include <memory>
#include <sstream>
#include <set>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
namespace syspulse::native {
namespace {
namespace fs=std::filesystem;
using J=json_object;
J* field(J* p,const char* k){J* r=nullptr;return p&&json_object_is_type(p,json_type_object)&&json_object_object_get_ex(p,k,&r)?r:nullptr;}
std::optional<std::string> str(J* p){if(!p||!json_object_is_type(p,json_type_string))return {};auto n=json_object_get_string_len(p);std::string s(json_object_get_string(p),static_cast<std::size_t>(n));if(s.size()>512||std::any_of(s.begin(),s.end(),[](unsigned char c){return c<32||c==127;}))return {};return s;}
// Called only after json-c has validated the complete JSON grammar. Scan
// string tokens for member names and compare their decoded values per object.
// json-c otherwise keeps the last duplicate member, hiding ambiguity.
bool uniqueObjectKeys(std::string_view input){
 struct Level{bool object;std::set<std::string> keys;};std::vector<Level> levels;
 for(std::size_t i=0;i<input.size();++i){
  const char c=input[i];
  if(c=='{'||c=='['){levels.push_back({c=='{',{}});continue;}
  if(c=='}'||c==']'){if(levels.empty())return false;levels.pop_back();continue;}
  if(c!='"')continue;
  const auto start=i++;for(;i<input.size()&&input[i]!='"';++i){if(input[i]=='\\')++i;}
  if(i>=input.size())return false;
  auto next=input.find_first_not_of(" \t\r\n",i+1);
  if(next==input.npos||input[next]!=':')continue;
  if(levels.empty()||!levels.back().object)return false;
  std::string token(input.substr(start,i-start+1));
  std::unique_ptr<J,decltype(&json_object_put)> key(json_tokener_parse(token.c_str()),json_object_put);
  if(!key||!json_object_is_type(key.get(),json_type_string))return false;
  std::string name(json_object_get_string(key.get()),static_cast<std::size_t>(json_object_get_string_len(key.get())));
  if(name.find('\0')!=name.npos||!levels.back().keys.insert(std::move(name)).second)return false;
 }
 return levels.empty();
}
J* variant(J* p,const char* k,const char* signature){auto* v=field(p,k);if(str(field(v,"type"))!=signature)return nullptr;return field(v,"data");}
std::optional<bool> boolean(J* p){if(!p||!json_object_is_type(p,json_type_boolean))return {};return json_object_get_boolean(p)!=0;}
std::optional<std::uint64_t> unsignedValue(J* p){if(!p||!json_object_is_type(p,json_type_int)||json_object_get_int64(p)<0)return {};return json_object_get_uint64(p);}
bool objectPath(std::string_view s){constexpr std::string_view prefix="/org/freedesktop/UDisks2/block_devices/";return s.rfind(prefix,0)==0&&s.size()>prefix.size()&&s.size()<=256&&std::all_of(s.begin()+static_cast<std::ptrdiff_t>(prefix.size()),s.end(),[](unsigned char c){return (c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='_';});}
bool canonicalDisplayPath(std::string_view s){
 if(s.empty()||s.front()!='/')return false;
 if(s=="/")return true;
 if(s.back()=='/')return false;
 s.remove_prefix(1);
 while(!s.empty()){const auto end=s.find('/');const auto part=s.substr(0,end);if(part.empty()||part=="."||part==".."||part.size()>255)return false;if(end==s.npos)break;s.remove_prefix(end+1);}
 return true;
}
std::optional<std::string> bytePath(J* a){
 if(!a||!json_object_is_type(a,json_type_array))return {};
 const auto n=json_object_array_length(a);if(n<2||n>1025)return {};
 std::string s;for(std::size_t i=0;i<n;++i){auto v=unsignedValue(json_object_array_get_idx(a,i));if(!v||*v>255||(i+1==n?*v!=0:(*v<32||*v==127)))return {};if(i+1<n)s+=static_cast<char>(*v);}
 if(!canonicalDisplayPath(s))return {};
 return s;
}
// UDisks sends byte arrays, not UTF-8 strings. Preserve non-ASCII path bytes
// unambiguously in evidence without emitting invalid UTF-8 or bidi controls.
std::string displayBytes(std::string_view s){
 constexpr char hex[]="0123456789ABCDEF";std::string out;
 for(unsigned char c:s){if(c>=128||c=='\\'){out+="\\x";out+=hex[c>>4];out+=hex[c&15];}else out+=static_cast<char>(c);}
 return out;
}
TechnologyOperationResult refuse(std::string s,int rc=2){return {rc,std::move(s)+"\n"};}
bool privateDir(const std::string& p){auto f=evidence_file::openPath(p,true);struct stat st{};return f.n>=0&&!fstat(f.n,&st)&&S_ISDIR(st.st_mode)&&st.st_uid==getuid()&&!(st.st_mode&07077)&&evidence_file::evidenceFilesystem(f.n)&&evidence_file::mountIdentity(f.n).has_value();}
bool privateFile(const std::string& p,std::uint64_t limit){auto f=evidence_file::openPath(p,false);struct stat st{};return f.n>=0&&!fstat(f.n,&st)&&evidence_file::regular(st)&&st.st_uid==getuid()&&!(st.st_mode&07077)&&st.st_nlink==1&&st.st_size>0&&static_cast<std::uint64_t>(st.st_size)<=limit&&evidence_file::evidenceFilesystem(f.n)&&evidence_file::mountIdentity(f.n).has_value();}
// Direct member admission also checks the enclosing workspace mount.
bool workspaceMember(const std::string& w,std::string_view name,bool directory){
 if(name.empty()||name=="."||name==".."||name.size()>255||name.find('/')!=name.npos||name.find('\0')!=name.npos)return false;
 auto root=evidence_file::openPath(w,true);struct stat rs{},st{},now{};
 if(root.n<0||fstat(root.n,&rs)||rs.st_uid!=getuid()||(rs.st_mode&07077)||!evidence_file::evidenceFilesystem(root.n))return false;
 const auto mount=evidence_file::mountIdentity(root.n);if(!mount)return false;
 const std::string member(name);evidence_file::Fd child(openat(root.n,member.c_str(),O_PATH|O_NOFOLLOW|O_CLOEXEC));
 if(child.n<0||fstat(child.n,&st)||st.st_uid!=getuid()||(st.st_mode&06022)||evidence_file::mountIdentity(child.n)!=mount||!evidence_file::evidenceFilesystem(child.n))return false;
 if(directory?!S_ISDIR(st.st_mode):(!evidence_file::regular(st)||st.st_nlink!=1))return false;
 auto named=evidence_file::openPath(w+"/"+member,directory);auto current=evidence_file::openPath(w,true);struct stat rootNow{};
 return named.n>=0&&!fstat(named.n,&now)&&evidence_file::same(st,now)&&evidence_file::mountIdentity(named.n)==mount&&current.n>=0&&!fstat(current.n,&rootNow)&&evidence_file::same(rs,rootNow)&&evidence_file::mountIdentity(current.n)==mount;
}
// Advisory headroom only. Available blocks are measured on the pinned
// workspace mount; another writer may still consume them after this check.
bool workspaceCapacity(const std::string& w,std::uint64_t required){
 constexpr std::uint64_t reserve=16ull*1024*1024;
 if(required>std::numeric_limits<std::uint64_t>::max()-reserve)return false;
 auto root=evidence_file::openPath(w,true);struct stat st{},now{};struct statvfs capacity{};
 if(root.n<0||fstat(root.n,&st)||st.st_uid!=getuid()||(st.st_mode&07077)||!evidence_file::evidenceFilesystem(root.n)||fstatvfs(root.n,&capacity)||(capacity.f_flag&ST_RDONLY)||!capacity.f_frsize)return false;
 const auto mount=evidence_file::mountIdentity(root.n);if(!mount)return false;
 // Ceiling division avoids multiplying potentially overflowing block counts.
 const auto need=required+reserve,block=static_cast<std::uint64_t>(capacity.f_frsize);
 const auto blocks=need/block+(need%block!=0);
 if(static_cast<std::uint64_t>(capacity.f_bavail)<blocks)return false;
 auto current=evidence_file::openPath(w,true);
 return current.n>=0&&!fstat(current.n,&now)&&evidence_file::same(st,now)&&evidence_file::mountIdentity(current.n)==mount;
}
bool snapshotId(std::string_view s){return s.size()==64&&std::all_of(s.begin(),s.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');});}
// Only a small, explicitly staged local data tree. No special nodes, aliases or nested mounts.
// statx mount identity distinguishes bind mounts even when st_dev is equal.
using evidence_file::mountIdentity;
// Descriptor-relative enumeration never follows a changed pathname into
// another directory. Recheck each child and directory after traversal.
using TreeManifest=std::map<std::string,std::string>;
std::optional<std::string> fileDigest(int pinned,const struct stat& st,std::chrono::steady_clock::time_point deadline){
 auto fd=evidence_file::readable(pinned,st);if(fd.n<0)return {};
 std::unique_ptr<EVP_MD_CTX,decltype(&EVP_MD_CTX_free)> ctx(EVP_MD_CTX_new(),EVP_MD_CTX_free);
 if(!ctx||EVP_DigestInit_ex(ctx.get(),EVP_sha256(),nullptr)!=1)return {};
 std::array<char,65536> buf{};std::uint64_t count=0;
 while(true){if(std::chrono::steady_clock::now()>deadline)return {};auto n=read(fd.n,buf.data(),buf.size());if(n<0&&errno==EINTR)continue;if(n<0)return {};if(!n)break;count+=static_cast<std::uint64_t>(n);if(count>static_cast<std::uint64_t>(st.st_size)||EVP_DigestUpdate(ctx.get(),buf.data(),static_cast<std::size_t>(n))!=1)return {};}
 struct stat after{};if(fstat(fd.n,&after)||!evidence_file::same(st,after)||count!=static_cast<std::uint64_t>(st.st_size))return {};
 std::array<unsigned char,32> digest{};unsigned size=0;if(EVP_DigestFinal_ex(ctx.get(),digest.data(),&size)!=1||size!=digest.size())return {};
 return std::string(reinterpret_cast<const char*>(digest.data()),digest.size());
}
bool admittedTree(const std::string& p,std::uint64_t byteCap,std::size_t entryCap,TreeManifest* manifest=nullptr){
 auto rootFd=evidence_file::openPath(p,true);struct stat root{},after{};
 if(rootFd.n<0||fstat(rootFd.n,&root)||root.st_uid!=getuid()||(root.st_mode&07077)||!evidence_file::evidenceFilesystem(rootFd.n))return false;
 const auto mount=mountIdentity(rootFd.n);if(!mount)return false;
 std::set<std::pair<dev_t,ino_t>> dirs{{root.st_dev,root.st_ino}};
 std::uint64_t bytes=0;std::size_t count=0;
 const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(manifest?12:4);
 struct DirClose{void operator()(DIR* d)const{closedir(d);}};
 auto walk=[&](auto&& self,int fd,const struct stat& initial,unsigned depth,const std::string& relative)->bool{
  if(depth>16||std::chrono::steady_clock::now()>deadline)return false;
  // Independent directory stream; never reopen using a mutable absolute path.
  const int copy=openat(fd,".",O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
  if(copy<0)return false;
  DIR* raw=fdopendir(copy);if(!raw){close(copy);return false;}
  std::unique_ptr<DIR,DirClose> stream(raw);
  for(;;){
   if(std::chrono::steady_clock::now()>deadline)return false;
   errno=0;auto* e=readdir(stream.get());if(!e){if(errno)return false;break;}
   const std::string name=e->d_name;if(name=="."||name=="..")continue;
   if(++count>entryCap)return false;
   struct stat st{},current{};evidence_file::Fd child(openat(fd,name.c_str(),O_PATH|O_NOFOLLOW|O_CLOEXEC));
   if(child.n<0||fstat(child.n,&st)||st.st_uid!=getuid()||st.st_dev!=root.st_dev||mountIdentity(child.n)!=mount||(st.st_mode&0022)||(st.st_mode&(S_ISUID|S_ISGID)))return false;
   if(S_ISREG(st.st_mode)){
    if(st.st_nlink!=1||st.st_size<0||static_cast<std::uint64_t>(st.st_size)>byteCap-bytes)return false;
    bytes+=static_cast<std::uint64_t>(st.st_size);
    if(manifest){auto digest=fileDigest(child.n,st,deadline);if(!digest||!manifest->emplace(relative+name,"F"+std::to_string(st.st_mode&0777)+":"+*digest).second)return false;}
   }else if(S_ISDIR(st.st_mode)){
    if(manifest&&!manifest->emplace(relative+name,"D"+std::to_string(st.st_mode&0777)).second)return false;
    if(!dirs.emplace(st.st_dev,st.st_ino).second||!self(self,child.n,st,depth+1,relative+name+"/"))return false;
   }else return false;
   // Verify the name still resolves to the exact observed mount and inode.
   evidence_file::Fd named(openat(fd,name.c_str(),O_PATH|O_NOFOLLOW|O_CLOEXEC));
   if(named.n<0||fstat(named.n,&current)||!evidence_file::same(st,current)||mountIdentity(named.n)!=mount)return false;
  }
  struct stat endState{};return !fstat(fd,&endState)&&evidence_file::same(initial,endState);
 };
 if(!walk(walk,rootFd.n,root,0,"")||!count)return false;
 auto current=evidence_file::openPath(p,true);
 return current.n>=0&&!fstat(current.n,&after)&&evidence_file::same(root,after)&&mountIdentity(current.n)==mount;
}
bool sourceTree(const std::string& p){return admittedTree(p,32ull*1024*1024,4096);}
// Repository is a separate bounded local tree, never a symlink or mounted
// subtree. The limits deliberately restrict this experimental staged workflow.
std::optional<TreeManifest> sourceManifest(const std::string& p){TreeManifest m;if(!admittedTree(p,32ull*1024*1024,4096,&m))return {};return m;}
std::optional<std::string> passwordFingerprint(const std::string& w){const auto path=w+"/password";if(!workspaceMember(w,"password",false)||!privateFile(path,4096))return {};auto result=technologyEvidence({"image-fingerprint",path});if(result.status||!workspaceMember(w,"password",false)||!privateFile(path,4096))return {};return result.report;}
bool repositoryTree(const std::string& p){return admittedTree(p,256ull*1024*1024,8192);}
bool localImage(const std::string& p){auto f=evidence_file::openPath(p,false);struct stat st{};return f.n>=0&&!fstat(f.n,&st)&&evidence_file::regular(st)&&st.st_uid==getuid()&&!(st.st_mode&06022)&&st.st_nlink==1&&st.st_size>0&&st.st_size<=32*1024*1024&&evidence_file::evidenceFilesystem(f.n)&&evidence_file::mountIdentity(f.n).has_value();}
bool verifiedImage(const std::string& p,const std::string& hash){return localImage(p)&&technologyEvidence({"verify-fingerprint",p,hash}).status==0;}
bool absent(const std::string& p){struct stat st{};return lstat(p.c_str(),&st)&&errno==ENOENT;}
}
bool stagedWorkspaceCapacityAdmitted(const std::string& w,std::uint64_t required){return getuid()!=0&&getuid()==geteuid()&&getgid()==getegid()&&workspaceCapacity(w,required);}
bool stagedWorkspaceMemberAdmitted(const std::string& w,std::string_view name,bool directory){return getuid()!=0&&getuid()==geteuid()&&getgid()==getegid()&&workspaceMember(w,name,directory);}
bool stagedRecoveryTreeAdmitted(const std::string& p){return getuid()!=0&&getuid()==geteuid()&&getgid()==getegid()&&sourceTree(p);}
bool stagedRecoveryTreesEqual(const std::string& first,const std::string& second){if(!getuid()||getuid()!=geteuid()||getgid()!=getegid())return false;const auto a=sourceManifest(first),b=sourceManifest(second);return a&&b&&*a==*b;}
bool stagedResticRepositoryAdmitted(const std::string& p){return getuid()!=0&&getuid()==geteuid()&&getgid()==getegid()&&repositoryTree(p);}
std::optional<std::vector<std::string>> resticSnapshotIds(std::string_view input){
 if(input.empty()||input.size()>256*1024||input.find('\0')!=input.npos)return {};
 std::unique_ptr<json_tokener,decltype(&json_tokener_free)> tok(json_tokener_new_ex(32),json_tokener_free);if(!tok)return {};
 json_tokener_set_flags(tok.get(),JSON_TOKENER_STRICT|JSON_TOKENER_VALIDATE_UTF8);
 std::unique_ptr<J,decltype(&json_object_put)> root(json_tokener_parse_ex(tok.get(),input.data(),static_cast<int>(input.size())),json_object_put);
 if(!root||json_tokener_get_error(tok.get())!=json_tokener_success||!json_object_is_type(root.get(),json_type_array)||json_object_array_length(root.get())>2048)return {};
 if(input.substr(json_tokener_get_parse_end(tok.get())).find_first_not_of(" \t\r\n")!=input.npos||!uniqueObjectKeys(input))return {};
 std::vector<std::string> ids;std::set<std::string> seen;
 for(std::size_t i=0;i<json_object_array_length(root.get());++i){
  auto id=str(field(json_object_array_get_idx(root.get(),i),"id"));
  if(!id||!snapshotId(*id)||!seen.insert(*id).second)return {};
  ids.push_back(std::move(*id));
 }
 return ids;
}
bool resticRestoreSizeAdmitted(std::string_view input){
 if(input.empty()||input.size()>16384||input.find('\0')!=input.npos)return false;
 std::unique_ptr<json_tokener,decltype(&json_tokener_free)> tok(json_tokener_new_ex(16),json_tokener_free);if(!tok)return false;
 json_tokener_set_flags(tok.get(),JSON_TOKENER_STRICT|JSON_TOKENER_VALIDATE_UTF8);
 std::unique_ptr<J,decltype(&json_object_put)> root(json_tokener_parse_ex(tok.get(),input.data(),static_cast<int>(input.size())),json_object_put);
 if(!root||json_tokener_get_error(tok.get())!=json_tokener_success||!json_object_is_type(root.get(),json_type_object)||input.substr(json_tokener_get_parse_end(tok.get())).find_first_not_of(" \t\r\n")!=input.npos||!uniqueObjectKeys(input))return false;
 auto size=unsignedValue(field(root.get(),"total_size")),count=unsignedValue(field(root.get(),"total_file_count")),snapshots=unsignedValue(field(root.get(),"snapshots_count"));
 // Upstream metadata estimate only; no claim of filesystem quota enforcement.
 return size&&count&&snapshots&&*snapshots==1&&*size<=32ull*1024*1024&&*count>0&&*count<=4096;
}
std::optional<std::string> structuredUdisks(std::string_view input){
 if(input.empty()||input.size()>256*1024||input.find('\0')!=input.npos)return {};
 std::unique_ptr<json_tokener,decltype(&json_tokener_free)> tok(json_tokener_new_ex(32),json_tokener_free);if(!tok)return {};
 json_tokener_set_flags(tok.get(),JSON_TOKENER_STRICT|JSON_TOKENER_VALIDATE_UTF8);
 std::unique_ptr<J,decltype(&json_object_put)> root(json_tokener_parse_ex(tok.get(),input.data(),static_cast<int>(input.size())),json_object_put);
 if(!root||json_tokener_get_error(tok.get())!=json_tokener_success)return {};
 const auto offset=json_tokener_get_parse_end(tok.get());if(input.substr(offset).find_first_not_of(" \t\r\n")!=input.npos||!uniqueObjectKeys(input))return {};
 if(str(field(root.get(),"type"))!="a{oa{sa{sv}}}")return {};
 auto* data=field(root.get(),"data");if(!data||!json_object_is_type(data,json_type_array)||json_object_array_length(data)!=1)return {};
 auto* objects=json_object_array_get_idx(data,0);if(!objects||!json_object_is_type(objects,json_type_object)||json_object_object_length(objects)>512)return {};
 std::ostringstream out;unsigned count=0;std::set<std::string> devices;out<<"Structured UDisks2 inventory (D-Bus ObjectManager)\n";
 json_object_object_foreach(objects,path,interfaces){
  if(!interfaces||!json_object_is_type(interfaces,json_type_object))return {};
  J* block=nullptr;if(!json_object_object_get_ex(interfaces,"org.freedesktop.UDisks2.Block",&block))continue;
  if(!block||!json_object_is_type(block,json_type_object))return {};
  if(!objectPath(path)||++count>128)return {};
  auto device=bytePath(variant(block,"Device","ay"));auto size=unsignedValue(variant(block,"Size","t"));auto system=boolean(variant(block,"HintSystem","b"));auto ro=boolean(variant(block,"ReadOnly","b"));
  if(!device||device->rfind("/dev/",0)!=0||!size||*size>static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())||!system||!ro||!devices.insert(*device).second)return {};
  out<<displayBytes(*device)<<" | "<<*size<<" bytes | system: "<<(*system?"yes":"no")<<" | read-only: "<<(*ro?"yes":"no")<<"\n";
  J* filesystem=nullptr;if(json_object_object_get_ex(interfaces,"org.freedesktop.UDisks2.Filesystem",&filesystem)){if(!filesystem||!json_object_is_type(filesystem,json_type_object))return {};auto* points=variant(filesystem,"MountPoints","aay");if(!points||!json_object_is_type(points,json_type_array)||json_object_array_length(points)>32)return {};out<<"  Mount points: "<<json_object_array_length(points)<<"\n";for(std::size_t i=0;i<json_object_array_length(points);++i){auto mount=bytePath(json_object_array_get_idx(points,i));if(!mount)return {};out<<"  "<<displayBytes(*mount)<<"\n";}}
  if(out.tellp()>60000)return {};
 }
 out<<"Block objects: "<<count<<"\nRead-only evidence; no mount, unmount, format, partition write or authorization requested.\n";return out.str();
}
TechnologyOperationResult technologyLive(const std::vector<std::string>& a){
 if(!getuid()||getuid()!=geteuid()||getgid()!=getegid())return refuse("Ordinary account required.",4);
 if(a==std::vector<std::string>{"udisks-inventory"}){auto raw=captureDiagnosticInspection({"/usr/bin/busctl","--system","--json=short","--timeout=3s","--allow-interactive-authorization=no","call","org.freedesktop.UDisks2","/org/freedesktop/UDisks2","org.freedesktop.DBus.ObjectManager","GetManagedObjects"});auto result=raw?structuredUdisks(*raw):std::nullopt;return result?TechnologyOperationResult{0,*result}:refuse("UDisks2 service unavailable or structured reply rejected; no storage action executed.",3);}
 if(a==std::vector<std::string>{"lynis-audit","REVIEW"}){
  const std::string tool="/usr/sbin/lynis";if(!adminTrustedExecutable(tool))return refuse("Lynis unavailable; audit not executed.",3);
  char path[]="/tmp/syspulse-tool-fixture-XXXXXX";auto* tmp=mkdtemp(path);if(!tmp)return refuse("Private audit workspace unavailable.",3);
  const std::string w(tmp);struct Cleanup{std::string p;~Cleanup(){std::error_code ec;fs::remove_all(p,ec);}} cleanup{w};
  // Explicit nonprivileged scan. No plugins, remote target, upload, update or remediation flags.
  // Local socket restrictions reduce coverage; not a general filesystem sandbox.
  auto output=captureTechnologyLocal({tool,"audit","system","--pentest","--quick","--quiet","--no-colors","--no-plugins","--logfile",w+"/audit.log","--report-file",w+"/report.dat"},w);
  if(!output)return refuse("Lynis audit did not complete within bounded fixture resources; no security conclusion.",3);
  if(!workspaceMember(w,"report.dat",false)||!privateFile(w+"/report.dat",1024*1024))return refuse("Lynis report is not a private staged member.",3);
  auto report=technologyOperation({"lynis-report",w+"/report.dat"});if(report.status)return refuse("Lynis completed but report evidence was rejected.",3);
  return {0,"Ordinary-account Lynis audit completed; coverage restricted by permissions. Private temporary report is summarized, then removed. No upload requested; new sockets and io_uring blocked, which limits audit coverage.\n"+report.report.substr(0,report.report.find("No audit was executed"))};
 }
 if(a.size()==5&&a[0]=="recovery-local"){
  const auto& w=a[1];const auto& action=a[2];const auto& hash=a[3];
  if((action!="ddrescue-copy"&&action!="partclone-clone"&&action!="partclone-check"&&action!="partclone-restore")||!snapshotId(hash)||a[4]!="APPLY"||!privateDir(w))return refuse("Use a private workspace, known operation, full input SHA256 and APPLY.");
  const auto input=w+"/input.img",output=w+"/output.img",map=w+"/rescue.map",log=w+"/partclone.log";
  if((!workspaceMember(w,"input.img",false)||!verifiedImage(input,hash))||!absent(output)||!absent(map)||!absent(log))return refuse("Private regular input up to 32 MiB and unused output, map and log names required.");
  const bool rescue=action=="ddrescue-copy";
  auto qualified=technologyQualification(rescue?"ddrescue":"partclone");if(qualified.status)return refuse("Upstream disposable fixture did not pass; no user image operation executed. "+qualified.report,3);
  if(!privateDir(w)||(!workspaceMember(w,"input.img",false)||!verifiedImage(input,hash))||!absent(output)||!absent(map)||!absent(log))return refuse("Workspace changed during qualification; no operation executed.");
  // Conservative output allowance; not an allocation or a quota.
  if(action!="partclone-check"&&!workspaceCapacity(w,64ull*1024*1024))return refuse("Insufficient verified workspace headroom for staged image output; no operation executed.",3);
  std::vector<std::string> cmd;
  if(rescue)cmd={"/usr/bin/ddrescue","-n",input,output,map};
  else if(action=="partclone-clone")cmd={"/usr/sbin/partclone.ext4","-c","-s",input,"-o",output,"-L",log};
  else if(action=="partclone-check")cmd={"/usr/sbin/partclone.chkimg","-s",input,"-L",log};
  else cmd={"/usr/sbin/partclone.ext4","-r","--restore_raw_file","-s",input,"-o",output,"-L",log};
  if(!captureTechnologyLocal(std::move(cmd),w)||(!workspaceMember(w,"input.img",false)||!verifiedImage(input,hash)))return refuse("Upstream operation failed or input changed. Preserve any partial output or map; do not retry blindly.",3);
  if(rescue){if(!workspaceMember(w,"rescue.map",false)||!privateFile(map,1024*1024)||!workspaceMember(w,"output.img",false))return refuse("Recovery map or output is not a private staged member; preserve evidence.",3);auto bytes=evidence_file::readStable(map,1024*1024);auto parsed=bytes?parseRescueMap(*bytes):std::nullopt;struct stat st{};if(!parsed||lstat(input.c_str(),&st)||parsed->represented!=static_cast<std::uint64_t>(st.st_size)||parsed->rescued!=parsed->represented||!verifiedImage(output,hash))return refuse("ddrescue output or complete-map readback did not verify; preserve evidence.",3);}
  else if(action=="partclone-clone"||action=="partclone-restore"){
   if((!workspaceMember(w,"output.img",false)||!localImage(output)))return refuse("Partclone output is not an admitted regular image; preserve output.",3);
   const auto before=technologyEvidence({"image-fingerprint",output});
   const auto check=action=="partclone-clone"?std::vector<std::string>{"/usr/sbin/partclone.chkimg","-s",output,"-L",log}:std::vector<std::string>{"/usr/sbin/e2fsck","-fn",output};
   if(before.status||!captureTechnologyLocal(check,w))return refuse("Partclone output check did not pass; preserve output.",3);
   const auto after=technologyEvidence({"image-fingerprint",output});
   if((!workspaceMember(w,"output.img",false)||!localImage(output))||after.status||before.report!=after.report||(!workspaceMember(w,"input.img",false)||!verifiedImage(input,hash)))return refuse("Image changed during read-only verification; preserve output, no success certified.",3);
  }
  return {0,"Upstream "+action+" completed with input revalidation and operation-specific readback. Regular-file workspace only, never a physical disk; no failing-device recovery or full user-data restore certification.\n"};
 }
 if(a.size()>=3&&a[0]=="restic-local"){
  const auto& w=a[1];const auto& action=a[2];const bool restore=action=="restore";const bool mutate=action=="init"||action=="backup"||restore;
  if((!mutate&&action!="snapshots"&&action!="check")||(restore?(a.size()!=5||!snapshotId(a[3])||a[4]!="APPLY"):(mutate?(a.size()!=4||a[3]!="APPLY"):a.size()!=3)))return refuse("Use restic-local PRIVATE_WORKSPACE init|backup APPLY; snapshots|check; restore FULL_SNAPSHOT_ID APPLY.");
  if(!privateDir(w)||(!workspaceMember(w,"password",false)||!privateFile(w+"/password",4096)))return refuse("A private ordinary-user workspace and existing private password file are required.");
  const auto repo=w+"/repository",src=w+"/source";
  if(action=="init"?!absent(repo):(!workspaceMember(w,"repository",true)||!stagedResticRepositoryAdmitted(repo)))return refuse("Repository must be new for init; otherwise a private local repository tree (256 MiB, 8192 entries, no links or nested mounts) is required.");
  if(action=="backup"&&(!workspaceMember(w,"source",true)||!stagedRecoveryTreeAdmitted(src)))return refuse("Source must be an explicitly staged private tree (32 MiB, 4096 entries, no links or special files).");
  const auto target=restore?w+"/restore-"+a[3]:std::string{};if(restore&&!absent(target))return refuse("Restore target already exists; never overwrite.");
  const auto qualified=technologyQualification("restic");if(qualified.status)return refuse("Restic fixture qualification did not pass; no user repository operation executed.",3);
  if(!privateDir(w)||(!workspaceMember(w,"password",false)||!privateFile(w+"/password",4096))||(action=="init"?!absent(repo):(!workspaceMember(w,"repository",true)||!stagedResticRepositoryAdmitted(repo)))||(action=="backup"&&(!workspaceMember(w,"source",true)||!stagedRecoveryTreeAdmitted(src)))||(restore&&!absent(target)))return refuse("Workspace changed during qualification; no operation executed.");
  const auto passwordBefore=passwordFingerprint(w);
  const auto sourceBefore=action=="backup"?sourceManifest(src):std::optional<TreeManifest>{};
  if(!passwordBefore||(action=="backup"&&!sourceBefore))return refuse("Cannot establish bounded private input content evidence; no repository operation executed.",3);
  std::vector<std::string> cmd{"/usr/bin/restic","--no-cache","--repo",repo,"--password-file",w+"/password"};
  if((action=="init"||action=="backup")&&!workspaceCapacity(w,64ull*1024*1024))return refuse("Insufficient verified workspace headroom for staged repository writes; no operation executed.",3);
  if(action=="init"){if(mkdir(repo.c_str(),0700)||!workspaceMember(w,"repository",true))return refuse("Cannot create and verify new private repository.");cmd.push_back("init");}
  else if(action=="backup")cmd.insert(cmd.end(),{"backup","--one-file-system",src});
  else if(action=="snapshots")cmd.insert(cmd.end(),{"snapshots","--json"});
  else if(action=="check")cmd.insert(cmd.end(),{"check","--read-data"});
  else {
   auto stats=cmd;stats.insert(stats.end(),{"stats","--mode","restore-size","--json",a[3]});
   const auto estimate=captureTechnologyLocal(std::move(stats),w);
   if(!estimate||!resticRestoreSizeAdmitted(*estimate))return refuse("Snapshot size/count estimate exceeds the staged restore policy or is unavailable. No restore target created.",3);
   if(!privateDir(w)||(!workspaceMember(w,"repository",true)||!stagedResticRepositoryAdmitted(repo))||passwordFingerprint(w)!=passwordBefore||!workspaceCapacity(w,32ull*1024*1024)||!absent(target)||mkdir(target.c_str(),0700)||!workspaceMember(w,"restore-"+a[3],true))return refuse("Restore workspace changed, headroom unavailable or target cannot be created and verified.");
   cmd.insert(cmd.end(),{"restore",a[3],"--target",target,"--verify"});
  }
  auto result=captureTechnologyLocal(std::move(cmd),w);if(!result)return refuse("Restic operation failed or exceeded bounds; preserve repository and inspect any partial output before retrying.",3);
  if(!workspaceMember(w,"repository",true)||!stagedResticRepositoryAdmitted(repo)||passwordFingerprint(w)!=passwordBefore)return refuse("Repository or password output exceeds staged admission or changed; preserve for review. No success certified.",3);
  if(action=="backup"&&(!workspaceMember(w,"source",true)||sourceManifest(src)!=sourceBefore))return refuse("Backup source content or layout changed or evidence unavailable; preserve repository for review. No success certified.",3);
  if(restore&&(!workspaceMember(w,"restore-"+a[3],true)||!stagedRecoveryTreeAdmitted(target)))return refuse("Restore returned but staged output admission failed; preserve output for review. No restore certification.",3);
  if(action=="snapshots"){auto ids=resticSnapshotIds(*result);if(!ids)return refuse("Snapshot response rejected.",3);std::ostringstream out;for(const auto& id:*ids)out<<id<<"\n";return {0,"Restic snapshot IDs (paths withheld):\n"+out.str()};}
  return {0,"Restic local "+action+" returned success after disposable fixture qualification. Explicitly staged, bounded local workflow only; no cloud, pruning, automatic retention or system rollback. Independent user-data restore acceptance remains required.\n"};
 }
 return refuse("Unknown technology live operation.");
}
}
