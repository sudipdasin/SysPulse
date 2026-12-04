// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/block_capture.hpp"
#include "syspulse/native/backup_media.hpp"
#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <string_view>
#include <utility>
#include <fcntl.h>
#include <linux/fs.h>
#include <openssl/evp.h>
#include <sys/ioctl.h>
#include <sys/file.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/xattr.h>
#include <sys/sysmacros.h>
#include <unistd.h>
namespace syspulse::native {
namespace fs=std::filesystem;
namespace {
constexpr std::uint64_t cap=2ULL*1024*1024*1024*1024, reserve=64ULL*1024*1024;
struct Fd { int n=-1; explicit Fd(int f=-1):n(f){} ~Fd(){if(n>=0)close(n);} Fd(const Fd&)=delete;Fd& operator=(const Fd&)=delete;Fd(Fd&& x) noexcept:n(std::exchange(x.n,-1)){} Fd& operator=(Fd&& x) noexcept {if(this!=&x){if(n>=0)close(n);n=std::exchange(x.n,-1);}return *this;} };
std::string hex(const unsigned char* b,std::size_t n){std::string s;for(std::size_t i=0;i<n;++i){s+="0123456789abcdef"[b[i]>>4];s+="0123456789abcdef"[b[i]&15];}return s;}
bool component(const std::string& s){return !s.empty()&&s!="."&&s!=".."&&s.size()<=255&&std::all_of(s.begin(),s.end(),[](unsigned char c){return c>=32&&c<127&&c!='/';});}
std::string id(dev_t d){return std::to_string(major(d))+":"+std::to_string(minor(d));}
bool absent(int d,const std::string& n){struct stat st{};return fstatat(d,n.c_str(),&st,AT_SYMLINK_NOFOLLOW)<0&&errno==ENOENT;}
bool directoryStat(int fd,struct stat& st,bool priv){return fd>=0&&!fstat(fd,&st)&&S_ISDIR(st.st_mode)&&st.st_uid==0&&!(st.st_mode&0022)&&(!priv||(st.st_mode&07777)==0700);}
struct Destination {Fd fd;std::string leaf;struct stat st{};};
std::optional<Destination> destination(const std::string& path){
 if(path.size()<3||path.size()>4096||path.front()!='/')return {};
 Fd dir(open("/",O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));struct stat st{};if(!directoryStat(dir.n,st,false))return {};
 std::size_t pos=1;for(unsigned depth=0;depth<128;++depth){auto end=path.find('/',pos);auto part=path.substr(pos,end==path.npos?path.npos:end-pos);if(!component(part))return {};
  if(end==path.npos){if(depth==0||!directoryStat(dir.n,st,true))return {};return Destination{std::move(dir),part,st};}
  Fd next(openat(dir.n,part.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));if(!directoryStat(next.n,st,false))return {};dir=std::move(next);pos=end+1;
 }return {};
}
bool spaceFor(int fd,std::uint64_t bytes){struct statvfs v{};return bytes&&bytes<=cap&&!fstatvfs(fd,&v)&&!(v.f_flag&ST_RDONLY)&&v.f_frsize&&v.f_bavail>=(bytes+reserve)/v.f_frsize+((bytes+reserve)%v.f_frsize!=0);}
bool writeAll(int fd,const unsigned char* p,std::size_t n){while(n){auto k=write(fd,p,n);if(k<0&&errno==EINTR)continue;if(k<=0)return false;p+=k;n-=static_cast<std::size_t>(k);}return true;}
// Exact-length reads; no sparse, truncated or silently padded result. The same
// digest routine is used for source, independent output readback and source re-read.
std::string digest(int fd,int copy,std::uint64_t bytes,const std::chrono::steady_clock::time_point end){
 if(lseek(fd,0,SEEK_SET)<0)return {};
 auto ctx=std::unique_ptr<EVP_MD_CTX,decltype(&EVP_MD_CTX_free)>(EVP_MD_CTX_new(),EVP_MD_CTX_free);if(!ctx||EVP_DigestInit_ex(ctx.get(),EVP_sha256(),nullptr)!=1)return {};
 std::array<unsigned char,65536> b{};std::uint64_t pos=0;
 while(pos<bytes){if(std::chrono::steady_clock::now()>end)return {};const auto want=static_cast<std::size_t>(std::min<std::uint64_t>(b.size(),bytes-pos));auto n=read(fd,b.data(),want);if(n<0&&errno==EINTR)continue;if(n<=0||(copy>=0&&!writeAll(copy,b.data(),static_cast<std::size_t>(n)))||EVP_DigestUpdate(ctx.get(),b.data(),static_cast<std::size_t>(n))!=1)return {};pos+=static_cast<std::uint64_t>(n);}
 unsigned char extra=0;ssize_t n;do{n=read(fd,&extra,1);}while(n<0&&errno==EINTR);if(n!=0)return {};
 std::array<unsigned char,32> hash{};unsigned len=0;return EVP_DigestFinal_ex(ctx.get(),hash.data(),&len)==1&&len==hash.size()?hex(hash.data(),len):std::string{};
}
bool emptyDir(const fs::path& p){std::error_code ec;fs::directory_iterator it(p,ec);return !ec&&it==fs::directory_iterator();}
std::string readId(const fs::path& p){std::ifstream f(p/"dev");std::string val,extra;if(!(f>>val)||f>>extra||val.size()>24||val.find_first_not_of("0123456789:")!=val.npos||std::count(val.begin(),val.end(),':')!=1)return {};return val;}
// Only direct physical-backed disks/partitions; reject stacked devices and
// inspect the complete parent disk family, including other partitions.
std::optional<std::set<std::string>> offlineFamily(const std::string& source){
 std::error_code ec;auto node=fs::canonical(fs::path("/sys/dev/block")/source,ec);if(ec)return {};
 auto part=fs::exists(node/"partition",ec);if(ec)return {};auto disk=part?node.parent_path():node;
 auto diskId=readId(disk);if(diskId.empty()||readId(node)!=source)return {};
 auto leaves=backupDiskLeaves("/sys",source);if(!leaves||*leaves!=DiskLeaves{diskId}||!emptyDir(disk/"slaves")||!emptyDir(disk/"holders"))return {};
 std::set<std::string> ids{diskId};unsigned count=0;
 for(fs::directory_iterator it(disk,ec),end;!ec&&it!=end;it.increment(ec)){if(++count>4096)return {};auto isPart=fs::exists(it->path()/"partition",ec);if(ec)return {};if(!isPart)continue;auto dev=readId(it->path());if(dev.empty()||!emptyDir(it->path()/"holders")||!ids.insert(dev).second)return {};}
 if(ec||!ids.count(source))return {};
 // Current namespace mount table plus swap devices. Exclusive block open is
 // additionally required; this check is not evidence about arbitrary hidden namespaces.
 std::ifstream mounts("/proc/self/mountinfo");std::string line;count=0;if(!mounts)return {};
 while(std::getline(mounts,line)){if(++count>100000||line.size()>65536)return {};std::istringstream row(line);std::string a,b,dev;if(!(row>>a>>b>>dev))return {};if(ids.count(dev))return {};}
 if(!mounts.eof())return {};
 std::ifstream swaps("/proc/swaps");if(!swaps||!std::getline(swaps,line)||line.rfind("Filename",0)!=0)return {};count=0;
 while(std::getline(swaps,line)){if(++count>4096||line.size()>65536)return {};std::istringstream row(line);std::string name;if(!(row>>name))return {};struct stat s{};if(stat(name.c_str(),&s))return {};if(ids.count(id(S_ISBLK(s.st_mode)?s.st_rdev:s.st_dev)))return {};}
 if(!swaps.eof())return {};
 return ids;
}
bool rootContext(){return getuid()==0&&geteuid()==0&&getgid()==getegid();}
}
namespace detail {
BlockCaptureResult captureVerifiedFd(int input,int directory,const std::string& leaf,std::uint64_t bytes,const std::function<bool()>& revalidate){
 BlockCaptureResult result;if(!component(leaf)||!bytes||bytes>cap||!revalidate||!revalidate()||!absent(directory,leaf)||!spaceFor(directory,bytes))return result;
 unsigned char rnd[16];if(getrandom(rnd,sizeof rnd,0)!=sizeof rnd)return result;
 const auto temp=".syspulse-disk-capture-"+hex(rnd,sizeof rnd);Fd out(openat(directory,temp.c_str(),O_RDWR|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600));if(out.n<0)return result;
 struct Cleanup{int fd;std::string n;~Cleanup(){unlinkat(fd,n.c_str(),0);}} cleanup{directory,temp};
 const auto end=std::chrono::steady_clock::now()+std::chrono::hours(24);
 auto hash=digest(input,out.n,bytes,end);if(hash.empty()||fsync(out.n)||digest(out.n,-1,bytes,end)!=hash||!revalidate()||digest(input,-1,bytes,end)!=hash||!revalidate())return result;
 struct stat file{},entry{};if(fstat(out.n,&file)||!S_ISREG(file.st_mode)||file.st_nlink!=1||file.st_size<0||static_cast<std::uint64_t>(file.st_size)!=bytes||fstatat(directory,temp.c_str(),&entry,AT_SYMLINK_NOFOLLOW)||entry.st_dev!=file.st_dev||entry.st_ino!=file.st_ino||!absent(directory,leaf))return result;
 if(linkat(directory,temp.c_str(),directory,leaf.c_str(),0))return result;
 result.published=true;result.sha256=hash;
 if(unlinkat(directory,temp.c_str(),0)||fsync(directory))return result;
 result.durable=true;return result;
}
namespace {
bool sha256Text(const std::string& s){return s.size()==64&&std::all_of(s.begin(),s.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');});}
bool record(int dir,const std::string& leaf,const std::string& text){
 if(!component(leaf))return false;
 Fd f(openat(dir,leaf.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600));
 if(f.n<0)return false;
 // Do not remove even a partial intent: uncertainty requires inspection.
 return writeAll(f.n,reinterpret_cast<const unsigned char*>(text.data()),text.size())&&!fsync(f.n)&&!fsync(dir);
}
bool exactRegular(int fd,struct stat& s,std::uint64_t bytes){return !fstat(fd,&s)&&S_ISREG(s.st_mode)&&s.st_nlink==1&&s.st_size>=0&&static_cast<std::uint64_t>(s.st_size)==bytes;}
bool sameFile(const struct stat& a,const struct stat& b){return a.st_dev==b.st_dev&&a.st_ino==b.st_ino;}
constexpr const char* holdAttribute="user.syspulse.image_restore_hold";
std::optional<std::string> readHold(int fd){
 std::array<char,512> b{};auto n=fgetxattr(fd,holdAttribute,b.data(),b.size());
 if(n<0)return errno==ENODATA?std::optional<std::string>(std::string{}):std::nullopt;
 if(n==0)return std::nullopt;
 return std::string(b.data(),static_cast<std::size_t>(n));
}
std::string token(const struct stat& dir,const std::string& leaf){return "SYSPULSE_IMAGE_HOLD_V1:"+std::to_string(dir.st_dev)+":"+std::to_string(dir.st_ino)+":"+leaf;}
bool held(int fd,const std::string& value){auto a=readHold(fd);return a&&*a==value;}
bool releaseHold(int fd,const std::string& value){return held(fd,value)&&!fremovexattr(fd,holdAttribute)&&!fsync(fd);}
std::string intentText(std::uint64_t bytes,const std::string& source,const std::string& pre,const struct stat& target){
 std::ostringstream r;r<<"SYSPULSE_IMAGE_RESTORE_V1\nbytes="<<bytes<<"\nsource_sha256="<<source<<"\npreimage_sha256="<<pre<<"\ntarget_dev="<<target.st_dev<<"\ntarget_inode="<<target.st_ino<<"\n";return r.str();
}
bool recordMatches(int d,const std::string& name,const std::string& expected){
 Fd f(openat(d,name.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC));struct stat s{};
 if(f.n<0||!exactRegular(f.n,s,expected.size())||s.st_uid!=geteuid()||(s.st_mode&0777)!=0600)return false;
 std::string b(expected.size(),'\0');std::size_t off=0;while(off<b.size()){auto n=read(f.n,b.data()+off,b.size()-off);if(n<0&&errno==EINTR)continue;if(n<=0)return false;off+=static_cast<std::size_t>(n);}return b==expected;
}

}
BlockRestoreResult restoreVerifiedImageFd(int image,int target,int directory,const std::string& leaf,std::uint64_t bytes,const std::string& expected,const std::function<bool()>& revalidate){
 BlockRestoreResult result;
 if(!component(leaf)||leaf.size()>220||!bytes||bytes>cap||!sha256Text(expected)||!revalidate)return result;
 const auto intent=leaf+".restore-intent",done=leaf+".restore-complete";
 struct stat src{},dst{},dir{};
 // Explicitly restrict the destructive primitive to real regular files until
 // the separate physical-device admission and recovery contract is qualified.
 if(!exactRegular(image,src,bytes)||!exactRegular(target,dst,bytes)||sameFile(src,dst)||fstat(directory,&dir)||!S_ISDIR(dir.st_mode)||dir.st_uid!=geteuid()||(dir.st_mode&07777)!=0700)return result;
 int sf=fcntl(image,F_GETFL),tf=fcntl(target,F_GETFL);
 if(sf<0||tf<0||(sf&O_ACCMODE)!=O_RDONLY||(tf&O_ACCMODE)!=O_RDWR||(tf&O_APPEND)||src.st_uid!=geteuid()||dst.st_uid!=geteuid()||(src.st_mode&0077)||(dst.st_mode&0077))return result;
 if(flock(image,LOCK_SH|LOCK_NB)||flock(target,LOCK_EX|LOCK_NB)||!held(target,{})||!held(image,{}))return result;
 auto valid=[&](){struct stat a{},b{},d{};return revalidate()&&exactRegular(image,a,bytes)&&exactRegular(target,b,bytes)&&sameFile(a,src)&&sameFile(b,dst)&&a.st_uid==geteuid()&&b.st_uid==geteuid()&&!(a.st_mode&0077)&&!(b.st_mode&0077)&&!fstat(directory,&d)&&sameFile(d,dir)&&d.st_uid==geteuid()&&(d.st_mode&07777)==0700;};
 auto end=std::chrono::steady_clock::now()+std::chrono::hours(24);
 if(!valid()||!absent(directory,leaf)||!absent(directory,intent)||!absent(directory,done)||digest(image,-1,bytes,end)!=expected)return result;
 auto pre=captureVerifiedFd(target,directory,leaf,bytes,valid);
 if(!pre.durable)return result;
 result.preimageSha256=pre.sha256;
 // Independent preimage re-open and hash before any destructive write.
 Fd saved(openat(directory,leaf.c_str(),O_RDONLY|O_NOFOLLOW|O_CLOEXEC));struct stat ss{},entry{};
 if(saved.n<0||!exactRegular(saved.n,ss,bytes)||ss.st_uid!=geteuid()||(ss.st_mode&0077)||sameFile(ss,src)||sameFile(ss,dst)||flock(saved.n,LOCK_SH|LOCK_NB))return result;
 auto preValid=[&](){struct stat current{};return !fstatat(directory,leaf.c_str(),&current,AT_SYMLINK_NOFOLLOW)&&sameFile(current,ss)&&current.st_nlink==1&&digest(saved.n,-1,bytes,end)==pre.sha256;};
 if(!valid()||!preValid()||digest(target,-1,bytes,end)!=pre.sha256||digest(image,-1,bytes,end)!=expected||!valid()||!absent(directory,done))return result;
 const auto text=intentText(bytes,expected,pre.sha256,dst), hold=token(dir,leaf);
 if(!record(directory,intent,text))return result;
 if(fsetxattr(target,holdAttribute,hold.data(),hold.size(),XATTR_CREATE)||fsync(target))return result;
 result.intentDurable=true;
 // A failed or interrupted transaction keeps the original preimage and intent.
 // No automatic replay, truncation, or retry on uncertain state.
 if(!valid()||!held(target,hold)||!recordMatches(directory,intent,text)||!preValid()||digest(image,-1,bytes,end)!=expected||digest(target,-1,bytes,end)!=pre.sha256||!valid()||lseek(target,0,SEEK_SET)<0)return result;
 result.writeStarted=true;
 const auto copied=digest(image,target,bytes,end);const bool flushed=fsync(target)==0;
 if(copied!=expected||!flushed||!valid()||digest(target,-1,bytes,end)!=expected||digest(image,-1,bytes,end)!=expected||!preValid()||!valid())return result;
 if(fstatat(directory,intent.c_str(),&entry,AT_SYMLINK_NOFOLLOW)||!S_ISREG(entry.st_mode)||entry.st_uid!=geteuid()||entry.st_nlink!=1)return result;
 result.verified=true;
 result.complete=held(target,hold)&&recordMatches(directory,intent,text)&&record(directory,done,text+"result=verified\n")&&releaseHold(target,hold);return result;
}

BlockRestoreResult recoverInterruptedImageFd(int target,int directory,const std::string& leaf,std::uint64_t bytes,const std::string& sourceSha,const std::string& preimageSha,const std::string& observedSha,const std::function<bool()>& revalidate){
 BlockRestoreResult result;
 if(!component(leaf)||leaf.size()>220||!bytes||bytes>cap||!sha256Text(sourceSha)||!sha256Text(preimageSha)||!sha256Text(observedSha)||!revalidate)return result;
 struct stat dst{},dir{},saved{};int flags=fcntl(target,F_GETFL);
 if(flags<0||(flags&O_ACCMODE)!=O_RDWR||(flags&O_APPEND)||!exactRegular(target,dst,bytes)||dst.st_uid!=geteuid()||(dst.st_mode&0077)||fstat(directory,&dir)||!S_ISDIR(dir.st_mode)||dir.st_uid!=geteuid()||(dir.st_mode&07777)!=0700||flock(target,LOCK_EX|LOCK_NB))return result;
 const auto hold=token(dir,leaf),intent=leaf+".restore-intent",text=intentText(bytes,sourceSha,preimageSha,dst);
 const auto partial=leaf+".interrupted-image",rollback=leaf+".rollback-intent",complete=leaf+".rollback-complete";
 Fd pre(openat(directory,leaf.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC));
 if(pre.n<0||!exactRegular(pre.n,saved,bytes)||saved.st_uid!=geteuid()||(saved.st_mode&0077)||sameFile(saved,dst)||flock(pre.n,LOCK_SH|LOCK_NB))return result;
 auto end=std::chrono::steady_clock::now()+std::chrono::hours(24);
 auto valid=[&](){struct stat a{},b{},c{};return revalidate()&&held(target,hold)&&exactRegular(target,a,bytes)&&sameFile(a,dst)&&!fstat(directory,&b)&&sameFile(b,dir)&&b.st_uid==geteuid()&&(b.st_mode&07777)==0700&&!fstatat(directory,leaf.c_str(),&c,AT_SYMLINK_NOFOLLOW)&&sameFile(c,saved)&&c.st_nlink==1&&recordMatches(directory,intent,text);};
 if(!valid()||digest(pre.n,-1,bytes,end)!=preimageSha||digest(target,-1,bytes,end)!=observedSha)return result;
 // A new rollback attempt always preserves the observed target, even if it is partially written.
 // Never replay an uncertain rollback. If the bytes already match the pre-image, a separately
 // reviewed reconciliation can finalize an existing attempt without further target writes.
 auto rollbackText=[&](const std::string& sha){return text+"observed_sha256="+sha+"\n";};
 std::string retainedHash;
 if(absent(directory,rollback)&&absent(directory,partial)&&absent(directory,complete)){
  auto archive=captureVerifiedFd(target,directory,partial,bytes,valid);
  if(!archive.durable||archive.sha256!=observedSha||!valid()||!record(directory,rollback,rollbackText(observedSha)))return result;
  retainedHash=observedSha;
 }else{
  if(observedSha!=preimageSha)return result;
  Fd preserved(openat(directory,partial.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC));struct stat s{};
  if(preserved.n<0||!exactRegular(preserved.n,s,bytes)||s.st_uid!=geteuid()||(s.st_mode&0077)||sameFile(s,dst)||sameFile(s,saved))return result;
  retainedHash=digest(preserved.n,-1,bytes,end);
  if(retainedHash.empty()||!recordMatches(directory,rollback,rollbackText(retainedHash)))return result;
 }
 result.intentDurable=true;result.preimageSha256=preimageSha;
 auto retainedValid=[&](){Fd f(openat(directory,partial.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC));struct stat s{};return f.n>=0&&exactRegular(f.n,s,bytes)&&s.st_uid==geteuid()&&!(s.st_mode&0077)&&!sameFile(s,dst)&&!sameFile(s,saved)&&digest(f.n,-1,bytes,end)==retainedHash&&recordMatches(directory,rollback,rollbackText(retainedHash));};
 if(!valid()||!retainedValid()||digest(pre.n,-1,bytes,end)!=preimageSha||digest(target,-1,bytes,end)!=observedSha||!valid())return result;
 if(observedSha!=preimageSha){if(lseek(target,0,SEEK_SET)<0)return result;result.writeStarted=true;auto copied=digest(pre.n,target,bytes,end);if(fsync(target)||copied!=preimageSha)return result;}
 if(fsync(target)||!valid()||!retainedValid()||digest(target,-1,bytes,end)!=preimageSha||digest(pre.n,-1,bytes,end)!=preimageSha||!valid())return result;
 result.verified=true;
 const auto completion=rollbackText(retainedHash)+"result=preimage-restored\n";
 result.complete=(recordMatches(directory,complete,completion)||(absent(directory,complete)&&record(directory,complete,completion)))&&releaseHold(target,hold);return result;
}

}
namespace {
bool imageName(const std::string& name){return component(name)&&name.size()>4&&name.size()<=180&&name.compare(name.size()-4,4,".img")==0;}
Fd imageWorkspace(const std::string& path){
 if(getuid()==0||getuid()!=geteuid()||getgid()!=getegid()||path.size()>4096||path.empty()||path[0]!='/'||fs::path(path).filename().string().rfind("SysPulse-image-recovery-",0)!=0)return Fd{};
 Fd d(open("/",O_RDONLY|O_DIRECTORY|O_CLOEXEC));std::size_t pos=1;
 for(unsigned depth=0;depth<128;++depth){auto end=path.find('/',pos);auto part=path.substr(pos,end==path.npos?path.npos:end-pos);if(!component(part)||d.n<0)return Fd{};
  d=Fd(openat(d.n,part.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));
  if(end==path.npos){struct stat st{};if(d.n<0||fstat(d.n,&st)||st.st_uid!=getuid()||(st.st_mode&07777)!=0700)return Fd{};return d;}pos=end+1;
 }return Fd{};
}
bool privateImage(const struct stat& s){return S_ISREG(s.st_mode)&&s.st_uid==getuid()&&s.st_nlink==1&&(s.st_mode&07777)==0600&&s.st_size>0&&static_cast<std::uint64_t>(s.st_size)<=cap;}
Fd imageMember(int directory,const std::string& name,int flags){
 struct stat before{},after{};if(!imageName(name)||fstatat(directory,name.c_str(),&before,AT_SYMLINK_NOFOLLOW)||!privateImage(before))return Fd{};
 Fd f(openat(directory,name.c_str(),flags|O_NONBLOCK|O_NOFOLLOW|O_CLOEXEC));if(f.n<0||fstat(f.n,&after)||!privateImage(after)||before.st_dev!=after.st_dev||before.st_ino!=after.st_ino)return Fd{};return f;
}
bool visibleOffline(const struct stat& source){
 std::error_code ec;unsigned count=0;
 for(fs::directory_iterator it("/sys/block",ec),end;!ec&&it!=end;it.increment(ec)){
  if(++count>8192)return false;
  if(it->path().filename().string().rfind("loop",0)!=0)continue;
  auto backing=it->path()/"loop"/"backing_file";bool exists=fs::exists(backing,ec);if(ec)return false;if(!exists)continue;
  std::ifstream f(backing);std::string name;char c;while(f.get(c)&&c!='\n'){if(name.size()>=4096)return false;name+=c;}
  struct stat st{};if(!f||name.empty()||name.front()!='/'||stat(name.c_str(),&st))return false;
  if(st.st_dev==source.st_dev&&st.st_ino==source.st_ino)return false;
 }return !ec;
}
bool namedImage(int directory,const std::string& name,int fd){struct stat f{},p{};return fd>=0&&!fstat(fd,&f)&&privateImage(f)&&!fstatat(directory,name.c_str(),&p,AT_SYMLINK_NOFOLLOW)&&privateImage(p)&&f.st_dev==p.st_dev&&f.st_ino==p.st_ino&&visibleOffline(f);}
bool sameWorkspace(const std::string& path,int fd){auto current=imageWorkspace(path);struct stat a{},b{};return current.n>=0&&!fstat(current.n,&a)&&!fstat(fd,&b)&&a.st_dev==b.st_dev&&a.st_ino==b.st_ino;}
bool approve(std::istream& in,std::string_view expected){for(char c:expected)if(in.get()!=c)return false;return true;}
int transactionResult(const detail::BlockRestoreResult& r,std::ostream& out){
 if(!r.preimageSha256.empty())out<<"Pre-image SHA256: "<<r.preimageSha256<<"\n";
 if(!r.complete){out<<"REFUSED or INCOMPLETE: retain all records and images. Do not replay uncertain writes. A held image requires explicit recovery.\n";return 4;}
 out<<"Verified regular-image transaction completed. No physical disk write or boot qualification.\n";return 0;
}
}
int runPrivateImageTransaction(const std::string& workspace,const std::string& source,const std::string& target,const std::string& preimage,const std::string& expected,std::istream& in,std::ostream& out,const std::function<bool()>& cancelled){
 auto refuse=[&](){out<<"REFUSED: private regular-image preflight, exact approval or cancellation check failed. Inspect the workspace, names, hashes, permissions and recovery hold; no new target write authorized.\n";return 2;};
 auto dir=imageWorkspace(workspace);if(dir.n<0||!imageName(preimage)||!detail::sha256Text(expected)||source==target||source==preimage||target==preimage)return refuse();
 auto src=imageMember(dir.n,source,O_RDONLY),dst=imageMember(dir.n,target,O_RDWR);struct stat a{},b{};
 if(src.n<0||dst.n<0||fstat(src.n,&a)||fstat(dst.n,&b)||a.st_size!=b.st_size||flock(src.n,LOCK_SH|LOCK_NB)||flock(dst.n,LOCK_EX|LOCK_NB)||!detail::held(dst.n,{}))return refuse();
 auto valid=[&](){return (!cancelled||!cancelled())&&sameWorkspace(workspace,dir.n)&&namedImage(dir.n,source,src.n)&&namedImage(dir.n,target,dst.n);};
 if(!valid()||!absent(dir.n,preimage))return refuse();
 auto bytes=static_cast<std::uint64_t>(a.st_size);auto end=std::chrono::steady_clock::now()+std::chrono::hours(24);
 auto before=digest(dst.n,-1,bytes,end);if(before.empty()||digest(src.n,-1,bytes,end)!=expected)return refuse();
 out<<"Offline regular-image restoration in "<<workspace<<"\nSource: "<<source<<" SHA256 "<<expected<<"\nTarget: "<<target<<" SHA256 "<<before<<"\nPre-image: "<<preimage<<" (new file), bytes: "<<bytes<<"\nStop all VM/other writers. Backup here may share storage. Cancellation after a write starts can leave a recovery hold. Type RESTORE PRIVATE IMAGE: "<<std::flush;
 if(!approve(in,"RESTORE PRIVATE IMAGE\n")||!valid()||digest(dst.n,-1,bytes,end)!=before)return refuse();
 return transactionResult(detail::restoreVerifiedImageFd(src.n,dst.n,dir.n,preimage,bytes,expected,valid),out);
}
int runPrivateImageRecovery(const std::string& workspace,const std::string& target,const std::string& preimage,const std::string& sourceSha,const std::string& preimageSha,const std::string& observedSha,std::istream& in,std::ostream& out,const std::function<bool()>& cancelled){
 auto refuse=[&](){out<<"REFUSED: private regular-image preflight, exact approval or cancellation check failed. Inspect the workspace, names, hashes, permissions and recovery hold; no new target write authorized.\n";return 2;};
 auto dir=imageWorkspace(workspace);if(dir.n<0||!imageName(preimage)||target==preimage||!detail::sha256Text(sourceSha)||!detail::sha256Text(preimageSha)||!detail::sha256Text(observedSha))return refuse();
 auto dst=imageMember(dir.n,target,O_RDWR),pre=imageMember(dir.n,preimage,O_RDONLY);struct stat a{},b{},d{};
 if(dst.n<0||pre.n<0||fstat(dst.n,&a)||fstat(pre.n,&b)||fstat(dir.n,&d)||a.st_size!=b.st_size||flock(dst.n,LOCK_EX|LOCK_NB)||flock(pre.n,LOCK_SH|LOCK_NB)||!detail::held(dst.n,detail::token(d,preimage)))return refuse();
 auto valid=[&](){return (!cancelled||!cancelled())&&sameWorkspace(workspace,dir.n)&&namedImage(dir.n,target,dst.n)&&namedImage(dir.n,preimage,pre.n);};
 auto bytes=static_cast<std::uint64_t>(a.st_size);auto end=std::chrono::steady_clock::now()+std::chrono::hours(24);
 if(!valid()||digest(dst.n,-1,bytes,end)!=observedSha||digest(pre.n,-1,bytes,end)!=preimageSha)return refuse();
 out<<"Recover held image "<<workspace<<"/"<<target<<"\nOriginal source SHA256 "<<sourceSha<<"\nRetained pre-image: "<<preimage<<"\nObserved SHA256 "<<observedSha<<"\nVerified pre-image SHA256 "<<preimageSha<<"\nThe interrupted target is preserved before any rollback write. Cancellation after a write starts can leave a recovery hold. Type RECOVER PRIVATE IMAGE: "<<std::flush;
 if(!approve(in,"RECOVER PRIVATE IMAGE\n")||!valid())return refuse();
 return transactionResult(detail::recoverInterruptedImageFd(dst.n,dir.n,preimage,bytes,sourceSha,preimageSha,observedSha,valid),out);
}

int runBlockCapture(const std::string& source,const std::string& target,std::istream& in,std::ostream& out){
 auto refusal=[&](){out<<"REFUSED: require a direct, offline, kernel-read-only physical block device and a root-owned 0700 directory on independently backed storage. No device writes.\n";return 2;};
 if(!rootContext()||source.rfind("/dev/",0)!=0||!component(source.substr(5)))return refusal();
 struct stat initial{};if(lstat(source.c_str(),&initial)||!S_ISBLK(initial.st_mode)||initial.st_uid!=0)return refusal();
 Fd input(open(source.c_str(),O_RDONLY|O_EXCL|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK));struct stat opened{};if(input.n<0||fstat(input.n,&opened)||!S_ISBLK(opened.st_mode)||opened.st_rdev!=initial.st_rdev||opened.st_ino!=initial.st_ino||opened.st_dev!=initial.st_dev)return refusal();
 auto dest=destination(target);if(!dest)return refusal();const auto sourceId=id(opened.st_rdev),targetId=id(dest->st.st_dev);
 std::uint64_t bytes=0;int ro=0;if(ioctl(input.n,BLKGETSIZE64,&bytes)||ioctl(input.n,BLKROGET,&ro)||ro!=1||!bytes||bytes>cap)return refusal();
 auto valid=[&](){struct stat st{},path{};int readOnly=0;std::uint64_t size=0;auto family=offlineFamily(sourceId);auto current=destination(target);
  return family&&current&&current->st.st_dev==dest->st.st_dev&&current->st.st_ino==dest->st.st_ino&&separateBackupDisks("/sys",targetId,{sourceId})&&!fstat(input.n,&st)&&S_ISBLK(st.st_mode)&&st.st_rdev==opened.st_rdev&&!lstat(source.c_str(),&path)&&path.st_dev==opened.st_dev&&path.st_ino==opened.st_ino&&path.st_rdev==opened.st_rdev&&!ioctl(input.n,BLKROGET,&readOnly)&&readOnly==1&&!ioctl(input.n,BLKGETSIZE64,&size)&&size==bytes&&absent(dest->fd.n,dest->leaf);};
 if(!valid()||!spaceFor(dest->fd.n,bytes))return refusal();
 out<<"Read-only block capture: "<<source<<" ("<<sourceId<<", "<<bytes<<" bytes)\nDestination: "<<target<<"\nIncludes all readable sectors, potentially confidential or deleted data. No encryption. Source must remain isolated; independent hardware and successful restore are not established by this operation. Type CAPTURE READ ONLY DISK: "<<std::flush;
 constexpr std::string_view approval="CAPTURE READ ONLY DISK\n";for(char c:approval)if(in.get()!=c)return 2;
 auto result=detail::captureVerifiedFd(input.n,dest->fd.n,dest->leaf,bytes,valid);
 if(!result.durable){out<<(result.published?"UNCERTAIN: output published but durability not established; do not trust or retry automatically.\n":"Capture refused or failed; no final image published. A crash may leave private staging data.\n");return 4;}
 out<<"Verified disk image SHA256: "<<result.sha256<<"\nRetain hash independently. No physical restoration or boot qualification performed.\n";return 0;
}
int runBlockRestoreReadiness(const std::string& image,const std::string& target,const std::string& preimage,const std::string& expected,std::ostream& out){
 auto refuse=[&](){out<<"REFUSED: offline physical restoration is not admitted. No device writes.\n";return 2;};
 if(!rootContext()||!detail::sha256Text(expected)||target.rfind("/dev/",0)!=0||!component(target.substr(5)))return refuse();
 auto src=destination(image),save=destination(preimage);if(!src||!save||!absent(save->fd.n,save->leaf))return refuse();
 Fd input(openat(src->fd.n,src->leaf.c_str(),O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK));struct stat im{},before{},opened{};
 if(input.n<0||fstat(input.n,&im)||!S_ISREG(im.st_mode)||im.st_uid!=0||im.st_nlink!=1||(im.st_mode&0077)||im.st_size<=0||flock(input.n,LOCK_SH|LOCK_NB)||lstat(target.c_str(),&before)||!S_ISBLK(before.st_mode)||before.st_uid!=0)return refuse();
 Fd disk(open(target.c_str(),O_RDONLY|O_EXCL|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK));
 if(disk.n<0||fstat(disk.n,&opened)||!S_ISBLK(opened.st_mode)||opened.st_rdev!=before.st_rdev||opened.st_ino!=before.st_ino||opened.st_dev!=before.st_dev)return refuse();
 auto dev=id(opened.st_rdev);std::error_code ec;auto node=fs::canonical(fs::path("/sys/dev/block")/dev,ec);if(ec||fs::exists(node/"partition",ec)||ec)return refuse();
 std::uint64_t bytes=0,sequence=0;int ro=0;
 if(ioctl(disk.n,BLKGETSIZE64,&bytes)||ioctl(disk.n,BLKROGET,&ro)||ioctl(disk.n,BLKGETDISKSEQ,&sequence)||!sequence||bytes>cap||bytes!=static_cast<std::uint64_t>(im.st_size)||!bytes||!offlineFamily(dev)||!separateBackupDisks("/sys",id(src->st.st_dev),{dev})||!separateBackupDisks("/sys",id(save->st.st_dev),{dev})||!spaceFor(save->fd.n,bytes))return refuse();
 auto end=std::chrono::steady_clock::now()+std::chrono::hours(24);
 if(digest(input.n,-1,bytes,end)!=expected)return refuse();
 std::uint64_t again=0;struct stat path{};
 if(ioctl(disk.n,BLKGETDISKSEQ,&again)||again!=sequence||lstat(target.c_str(),&path)||path.st_ino!=opened.st_ino||path.st_dev!=opened.st_dev||path.st_rdev!=opened.st_rdev||!offlineFamily(dev))return refuse();
 out<<"READ-ONLY PREFLIGHT: source hash, equal disk capacity, disk sequence, visible offline family and independent backing checks passed. Target kernel read-only flag: "<<ro<<". No physical writes are enabled; actual block-device backup/restore and boot qualification required.\n";return 3;
}

}
