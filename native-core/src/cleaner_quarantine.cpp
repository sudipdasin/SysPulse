// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/technology_operations.hpp"
#include "syspulse/native/technology_evidence.hpp"
#include "syspulse/native/cleanerml_review.hpp"
#include "evidence_file.hpp"
#include <algorithm>
#include <array>
#include <openssl/rand.h>
#include <openssl/sha.h>
#include <zlib.h>
#include <sys/syscall.h>
#include <linux/fs.h>
#include <sys/xattr.h>
namespace syspulse::native {
namespace {
using namespace evidence_file;
TechnologyOperationResult fail(std::string msg,int code=2){return {code,std::move(msg)+"\n"};}
bool hex(std::string_view s,std::size_t n){return s.size()==n&&std::all_of(s.begin(),s.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');});}
std::string randomId(){std::array<unsigned char,16> b{};if(RAND_bytes(b.data(),b.size())!=1)return {};std::string out;for(auto x:b){out+="0123456789abcdef"[x>>4];out+="0123456789abcdef"[x&15];}return out;}
bool ownedDir(int fd,bool privateOnly=false){struct stat st{};return fd>=0&&!fstat(fd,&st)&&S_ISDIR(st.st_mode)&&st.st_uid==getuid()&&!(st.st_mode&(privateOnly?0077:0022));}
bool sameObject(const struct stat& a,const struct stat& b){return a.st_dev==b.st_dev&&a.st_ino==b.st_ino&&a.st_uid==b.st_uid&&a.st_mode==b.st_mode&&a.st_size==b.st_size&&a.st_nlink==b.st_nlink;}
bool stableDir(const std::string& path,int fd){auto check=openPath(path,true);struct stat a{},b{};return check.n>=0&&!fstat(check.n,&a)&&!fstat(fd,&b)&&a.st_dev==b.st_dev&&a.st_ino==b.st_ino&&ownedDir(fd);}
bool eligible(const struct stat& st){return regular(st)&&st.st_uid==getuid()&&st.st_nlink==1&&!(st.st_mode&0022)&&st.st_size<=64*1024*1024;}
bool durableReceipt(int fd,std::string_view data){Fd out(openat(fd,"receipt",O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600));if(out.n<0)return false;while(!data.empty()){auto n=write(out.n,data.data(),data.size());if(n<0&&errno==EINTR)continue;if(n<=0)return false;data.remove_prefix(static_cast<std::size_t>(n));}return !fsync(out.n)&&!fsync(fd);}
bool verified(const std::string& p,const std::string& h){return technologyEvidence({"verify-fingerprint",p,h}).status==0;}
// R151: bounded compressed quarantine; no user-data purge and no external command.
constexpr std::size_t compactLimit=16u*1024u*1024u;
std::string digest(std::string_view bytes){std::array<unsigned char,SHA256_DIGEST_LENGTH> d{};if(!SHA256(reinterpret_cast<const unsigned char*>(bytes.data()),bytes.size(),d.data()))return {};std::string out;for(auto c:d){out+="0123456789abcdef"[c>>4];out+="0123456789abcdef"[c&15];}return out;}
void put32(std::string& out,std::uint32_t v){for(unsigned i=0;i<4;++i)out+=static_cast<char>((v>>(i*8))&255u);}
std::uint32_t get32(std::string_view in){std::uint32_t v=0;for(unsigned i=0;i<4;++i)v|=static_cast<std::uint32_t>(static_cast<unsigned char>(in[i]))<<(i*8);return v;}
struct Expanded{std::string bytes;mode_t mode;};
std::optional<Expanded> expand(std::string_view archive,const std::string& expected){
 if(archive.size()<=12||archive.substr(0,4)!="SPQ1")return {};
 const auto size=get32(archive.substr(4,4)),mode=get32(archive.substr(8,4));
 if(!size||size>compactLimit||(mode!=0600&&mode!=0644))return {};
 Expanded r{std::string(size,'\0'),static_cast<mode_t>(mode)};uLongf produced=size;uLong consumed=archive.size()-12;
 if(uncompress2(reinterpret_cast<Bytef*>(r.bytes.data()),&produced,reinterpret_cast<const Bytef*>(archive.data()+12),&consumed)!=Z_OK||produced!=size||consumed!=archive.size()-12||digest(r.bytes)!=expected)return {};
 return r;
}
std::optional<std::string> compressPayload(std::string_view bytes,mode_t mode){
 if(bytes.empty()||bytes.size()>compactLimit||(mode!=0600&&mode!=0644))return {};
 std::string r="SPQ1";put32(r,static_cast<std::uint32_t>(bytes.size()));put32(r,mode);uLongf cap=compressBound(bytes.size());r.resize(12+cap);
 if(compress2(reinterpret_cast<Bytef*>(r.data()+12),&cap,reinterpret_cast<const Bytef*>(bytes.data()),bytes.size(),Z_BEST_SPEED)!=Z_OK)return {};
 r.resize(12+cap);if(r.size()>=bytes.size())return {};return r;
}
bool writeNew(int dir,const char* name,std::string_view bytes,mode_t mode=0600){
 Fd f(openat(dir,name,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600));if(f.n<0)return false;
 while(!bytes.empty()){auto n=write(f.n,bytes.data(),bytes.size());if(n<0&&errno==EINTR)continue;if(n<=0)return false;bytes.remove_prefix(static_cast<std::size_t>(n));}
 return !fchmod(f.n,mode)&&!fsync(f.n)&&!fsync(dir);
}
bool absentAt(int dir,const char* name){struct stat st{};return fstatat(dir,name,&st,AT_SYMLINK_NOFOLLOW)&&errno==ENOENT;}

}
TechnologyOperationResult cleanerQuarantine(const std::vector<std::string>& a){
 if(!getuid()||getuid()!=geteuid()||getgid()!=getegid())return fail("Ordinary account required.");
 const bool restore=!a.empty()&&a[0]=="cleanerml-restore";
 const bool compact=!a.empty()&&a[0]=="cleanerml-compact";const bool existing=restore||compact;
 if((existing?a.size()!=6:a.size()!=5)||a.back()!="APPLY"||!hex(a[3],64)||(existing&&!hex(a[4],32)))return fail("Exact reviewed rule, selector, SHA256 and APPLY required; restore and compact also require transaction ID.");
 auto xml=readStable(a[1],65536);auto rule=xml?reviewCleanerRule(*xml):std::nullopt;auto home=cleanerAccountHome();if(!rule||!home||std::find(rule->paths.begin(),rule->paths.end(),a[2])==rule->paths.end())return fail("Rule or exact selector rejected.");
 const auto source=*home+a[2].substr(5);auto slash=source.rfind('/');const auto parent=source.substr(0,slash),leaf=source.substr(slash+1),cache=*home+"/.cache",qpath=cache+"/.syspulse-quarantine";
 auto h=openPath(*home,true),c=openPath(cache,true),p=openPath(parent,true);if(!ownedDir(h.n))return fail("Account home rejected: require owned, non-symlink directory without group or world write permissions.");
 if(!ownedDir(c.n))return fail("Account cache rejected: require owned, non-symlink directory without group or world write permissions.");
 if(!ownedDir(p.n))return fail("Selected parent rejected: require owned, non-symlink directory without group or world write permissions.");
 struct stat homeStat{},parentStat{};if(fstat(c.n,&homeStat)||fstat(p.n,&parentStat)||homeStat.st_dev!=parentStat.st_dev)return fail("Cross-device cleanup refused: selected parent and account cache must share a filesystem.");
 struct stat selected{};if(!existing){if(fstatat(p.n,leaf.c_str(),&selected,AT_SYMLINK_NOFOLLOW)||!eligible(selected)||selected.st_dev!=homeStat.st_dev||!verified(source,a[3]))return fail("File unavailable, changed, too large, aliased or digest mismatch.");}
 if(!existing&&mkdirat(c.n,".syspulse-quarantine",0700)&&errno!=EEXIST)return fail("Cannot create private quarantine.");
 Fd q(openat(c.n,".syspulse-quarantine",O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));if(!ownedDir(q.n,true)||!stableDir(qpath,q.n))return fail("Private quarantine unavailable.");struct stat qst{};if(fstat(q.n,&qst)||qst.st_dev!=homeStat.st_dev)return fail("Cross-device quarantine refused.");
 const auto id=existing?a[4]:randomId();if(id.empty())return fail("Cannot generate transaction ID.");
 if(!existing&&mkdirat(q.n,id.c_str(),0700))return fail("Cannot allocate new transaction.");
 Fd txn(openat(q.n,id.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));const auto txnpath=qpath+"/"+id,payload=txnpath+"/payload",receipt=std::string("SYSPULSE-CLEANER-1\n")+a[2]+"\n"+a[3]+"\n";
 auto uncertain=[&]{return fail("Quarantine outcome uncertain. Preserve transaction "+id+" and inspect the source and payload; do not retry blindly.",4);};
 if(!ownedDir(txn.n,true)||!stableDir(txnpath,txn.n))return uncertain();
 if(existing){
  auto record=readStable(txnpath+"/receipt",4096);if(!record||*record!=receipt)return fail("Receipt verification failed; no operation executed.");
  const bool plain=!absentAt(txn.n,"payload"),packed=!absentAt(txn.n,"payload.z");
  if(plain&&packed)return uncertain(); // interrupted transition: preserve both representations
  if(!stableDir(parent,p.n)||!stableDir(cache,c.n)||!stableDir(txnpath,txn.n))return uncertain();
  if(compact){
   if(!plain||packed||!absentAt(txn.n,"compact.receipt")||!absentAt(txn.n,"restore.tmp")||fstatat(txn.n,"payload",&selected,AT_SYMLINK_NOFOLLOW)||!eligible(selected)||selected.st_size<=0||static_cast<std::uint64_t>(selected.st_size)>compactLimit)return fail("Compaction requires an intact, uncompacted private payload up to 16 MiB.");
   auto pinned=openPath(payload,false);auto fd=readable(pinned.n,selected);
   if(fd.n<0||selected.st_gid!=getgid()||flistxattr(fd.n,nullptr,0)!=0)return fail("Payload has unsupported group, ACL or extended attributes; original preserved.",3);
   auto bytes=readStable(payload,compactLimit);if(!bytes||digest(*bytes)!=a[3])return fail("Payload SHA256 verification failed.");
   auto archive=compressPayload(*bytes,selected.st_mode&0777);if(!archive)return fail("Payload is not eligible or not compressible; original preserved.",3);
   if(!writeNew(txn.n,"payload.z",*archive))return uncertain();
   auto stored=readStable(txnpath+"/payload.z",compactLimit);auto decoded=stored?expand(*stored,a[3]):std::nullopt;struct stat now{},zstat{};
   if(!decoded||decoded->bytes!=*bytes||decoded->mode!=(selected.st_mode&0777)||fstatat(txn.n,"payload.z",&zstat,AT_SYMLINK_NOFOLLOW)||!eligible(zstat)||fstatat(txn.n,"payload",&now,AT_SYMLINK_NOFOLLOW)||!same(selected,now)||!stableDir(txnpath,txn.n)||!verified(payload,a[3]))return uncertain();
   if(zstat.st_blocks>=selected.st_blocks){ // no measured allocation benefit; preserve original
    if(unlinkat(txn.n,"payload.z",0)||fsync(txn.n))return uncertain();
    return fail("Compression would not reduce allocated blocks; original preserved.",3);
   }
   const auto binding=std::string("SYSPULSE-COMPACT-1\n")+digest(*stored)+"\n";
   if(!writeNew(txn.n,"compact.receipt",binding)||readStable(txnpath+"/compact.receipt",4096)!=binding||!stableDir(txnpath,txn.n)||!verified(payload,a[3]))return uncertain();
   auto boundArchive=readStable(txnpath+"/payload.z",compactLimit);if(!boundArchive||digest(*boundArchive)!=digest(*stored))return uncertain();
   if(unlinkat(txn.n,"payload",0)||fsync(txn.n))return uncertain();
   return {0,"Compacted verified quarantine; original bytes recoverable. Transaction: "+id+"\nAllocated payload blocks reduced by approximately "+std::to_string(static_cast<unsigned long long>(selected.st_blocks-zstat.st_blocks)*512ull)+" bytes; actual free-space change is filesystem-dependent. Restore preserves bytes and basic mode, not timestamps or extended attributes.\n"};
  }
  if(packed){
   struct stat zst{};if(!absentAt(p.n,leaf.c_str()))return fail("Restore destination exists; no overwrite.",4);
   if(!absentAt(txn.n,"restore.tmp")||fstatat(txn.n,"payload.z",&zst,AT_SYMLINK_NOFOLLOW)||!eligible(zst))return uncertain();
   auto archive=readStable(txnpath+"/payload.z",compactLimit);auto decoded=archive?expand(*archive,a[3]):std::nullopt;
   if(!decoded)return fail("Compressed payload SHA256 or format verification failed; no restore executed.");
   // Old R151 archives did not bind the mode header to a durable checksum.
   // Restore legacy bytes privately, never trust an unbound world-readable mode.
   const bool legacy=absentAt(txn.n,"compact.receipt");
   if(legacy)decoded->mode=0600;
   else {auto binding=readStable(txnpath+"/compact.receipt",4096);if(!binding||*binding!=std::string("SYSPULSE-COMPACT-1\n")+digest(*archive)+"\n")return fail("Compressed representation receipt mismatch; no restore executed.");}
   if(!writeNew(txn.n,"restore.tmp",decoded->bytes,decoded->mode)||!verified(txnpath+"/restore.tmp",a[3])||!stableDir(parent,p.n)||!stableDir(txnpath,txn.n))return uncertain();
   if(syscall(SYS_renameat2,txn.n,"restore.tmp",p.n,leaf.c_str(),RENAME_NOREPLACE)||fsync(p.n)||fsync(txn.n)||!verified(source,a[3]))return uncertain();
   struct stat now{};if(fstatat(txn.n,"payload.z",&now,AT_SYMLINK_NOFOLLOW)||!same(zst,now)||unlinkat(txn.n,"payload.z",0)||fsync(txn.n))return uncertain();
   return {0,"Restored verified compressed cache file. Transaction: "+id+"\nBytes verified; "+std::string(legacy?"legacy archive restored privately (0600); original mode unbound.":"basic mode verified against bound compressed representation.")+" Timestamps and extended attributes not preserved.\n"};
  }
  if(!plain||fstatat(txn.n,"payload",&selected,AT_SYMLINK_NOFOLLOW)||!eligible(selected)||!verified(payload,a[3]))return fail("Payload verification failed; no restore executed.");
 }
 else if(!durableReceipt(txn.n,receipt)||fsync(q.n)||fsync(c.n))return uncertain();
 if(!stableDir(parent,p.n)||!stableDir(cache,c.n)||!stableDir(txnpath,txn.n))return uncertain();
 const auto from=restore?txn.n:p.n,to=restore?p.n:txn.n;const auto* fromName=restore?"payload":leaf.c_str();const auto* toName=restore?leaf.c_str():"payload";
 struct stat now{};if(fstatat(from,fromName,&now,AT_SYMLINK_NOFOLLOW)||!same(selected,now))return uncertain();
 if(syscall(SYS_renameat2,from,fromName,to,toName,RENAME_NOREPLACE))return fail("No-overwrite move refused. Existing files preserved. Transaction: "+id,4);
 if(fstatat(to,toName,&now,AT_SYMLINK_NOFOLLOW)||!sameObject(selected,now)||fsync(from)||fsync(to)||!verified(restore?source:payload,a[3]))return uncertain();
 return {0,std::string(restore?"Restored":"Quarantined")+" verified exact cache file. Transaction: "+id+"\nNo file permanently deleted. Quarantine on the same filesystem does not reclaim disk space. Close affected applications before cleanup.\n"};
}
}
