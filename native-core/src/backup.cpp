// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/backup.hpp"
#include "evidence_file.hpp"
#include <array>
#include <algorithm>
#include <chrono>
#include <limits>
#include <utility>
#include <istream>
#include <ostream>
#include <filesystem>
#include <fstream>
#if defined(__linux__)
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/file.h>
#include <sys/random.h>
#include <openssl/evp.h>
#include <cerrno>
#endif
namespace syspulse::native {
#if defined(__linux__)
namespace {
struct Fd {int n=-1;explicit Fd(int x=-1):n(x){}~Fd(){if(n>=0)close(n);}Fd(const Fd&)=delete;Fd& operator=(const Fd&)=delete;Fd(Fd&& x)noexcept:n(std::exchange(x.n,-1)){}Fd& operator=(Fd&& x)noexcept{if(this!=&x){if(n>=0)close(n);n=std::exchange(x.n,-1);}return *this;}};
constexpr std::uint64_t limit=64ULL*1024*1024, verifiedLimit=256ULL*1024*1024, imageLimit=2ULL*1024*1024*1024*1024;
bool validDigest(const std::string& s){return s.size()==64&&std::all_of(s.begin(),s.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');});}
bool ordinary(){return getuid()!=0&&getuid()==geteuid()&&getgid()==getegid();}
bool partOk(const std::string& s){if(s.empty()||s=="."||s==".."||s.size()>255)return false;for(unsigned char ch:s)if(ch<32||ch==127)return false;return true;}
struct Parent {Fd fd;std::string leaf;};
std::optional<Parent> parent(const std::string& path){if(path.size()<2||path.size()>4096||path.front()!='/')return {};Fd dir(open("/",O_RDONLY|O_DIRECTORY|O_CLOEXEC));if(dir.n<0)return {};std::size_t pos=1;for(unsigned i=0;i<128;++i){auto end=path.find('/',pos);auto part=path.substr(pos,end==path.npos?path.npos:end-pos);if(!partOk(part))return {};if(end==path.npos)return Parent{std::move(dir),part};Fd next(openat(dir.n,part.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));if(next.n<0)return {};dir=std::move(next);pos=end+1;}return {};}
bool same(const struct stat& a,const struct stat& b){return a.st_dev==b.st_dev&&a.st_ino==b.st_ino&&a.st_uid==b.st_uid&&a.st_gid==b.st_gid&&a.st_mode==b.st_mode&&a.st_nlink==b.st_nlink&&a.st_size==b.st_size&&a.st_mtim.tv_sec==b.st_mtim.tv_sec&&a.st_mtim.tv_nsec==b.st_mtim.tv_nsec&&a.st_ctim.tv_sec==b.st_ctim.tv_sec&&a.st_ctim.tv_nsec==b.st_ctim.tv_nsec;}
bool validFile(const struct stat& a,std::uint64_t cap=limit){return S_ISREG(a.st_mode)&&a.st_uid==getuid()&&a.st_nlink==1&&a.st_size>=0&&static_cast<std::uint64_t>(a.st_size)<=cap;}
// Pin the candidate before opening it for data I/O: a device, FIFO or symlink
// must not be opened merely to decide whether it is an admissible source.
Fd openRegular(const Parent& p,std::uint64_t cap){
    Fd pinned(openat(p.fd.n,p.leaf.c_str(),O_PATH|O_NOFOLLOW|O_CLOEXEC));struct stat st{};
    if(pinned.n<0||fstat(pinned.n,&st)||!validFile(st,cap))return Fd();
    auto reader=evidence_file::readable(pinned.n,st);return Fd(std::exchange(reader.n,-1));
}
bool absent(int fd,const std::string& leaf){struct stat st{};return fstatat(fd,leaf.c_str(),&st,AT_SYMLINK_NOFOLLOW)<0&&errno==ENOENT;}
bool ownedDir(int fd,struct stat& s){return !fstat(fd,&s)&&S_ISDIR(s.st_mode)&&s.st_uid==getuid()&&!(s.st_mode&0022);}
bool offlineImage(const struct stat& source){
    namespace fs=std::filesystem;std::error_code ec;fs::directory_iterator it("/sys/block",ec),end;unsigned count=0;if(ec)return false;
    for(;it!=end;it.increment(ec)){if(ec||++count>8192)return false;if(it->path().filename().string().rfind("loop",0)!=0)continue;
        auto backing=it->path()/"loop"/"backing_file";bool exists=fs::exists(backing,ec);if(ec)return false;if(!exists)continue;
        std::ifstream f(backing);std::string name;char ch;while(f.get(ch)&&ch!='\n'){if(name.size()>=4096)return false;name+=ch;}
        struct stat st{};if(!f||name.empty()||name.front()!='/'||stat(name.c_str(),&st))return false;
        if(st.st_dev==source.st_dev&&st.st_ino==source.st_ino)return false;
    }return !ec;
}
bool spaceFor(int fd,std::uint64_t bytes){struct statvfs v{};constexpr std::uint64_t reserve=64ULL*1024*1024;return !fstatvfs(fd,&v)&&!(v.f_flag&ST_RDONLY)&&v.f_frsize&&v.f_bavail>=(bytes+reserve)/v.f_frsize+((bytes+reserve)%v.f_frsize!=0);}
std::string hex(const unsigned char* b,std::size_t n){const char* d="0123456789abcdef";std::string out;out.reserve(n*2);for(std::size_t i=0;i<n;++i){out+=d[b[i]>>4];out+=d[b[i]&15];}return out;}
bool writeAll(int fd,const unsigned char* b,std::size_t n){while(n){auto w=write(fd,b,n);if(w<0&&errno==EINTR)continue;if(w<=0)return false;b+=w;n-=static_cast<std::size_t>(w);}return true;}
}
struct BackupReview::Impl {std::optional<CopyPlan> plan;std::string expected;bool image{};struct stat source{},destDir{};std::chrono::steady_clock::time_point expires;};
#else
struct BackupReview::Impl {};
#endif
BackupReview::BackupReview():p(std::make_unique<Impl>()){} BackupReview::~BackupReview()=default;
void BackupReview::cancel(){
#if defined(__linux__)
    p->plan.reset();p->expected.clear();p->image=false;
#endif
}
std::optional<CopyPlan> BackupReview::prepare(const std::string& source,const std::string& destination){cancel();
#if defined(__linux__)
    if(!ordinary()||source==destination)return {};
    auto s=parent(source),d=parent(destination);if(!s||!d)return {};
    struct stat st{},dt{};Fd input=openRegular(*s,limit);
    if(input.n<0||fstat(input.n,&st)||!validFile(st)||!ownedDir(d->fd.n,dt)||!absent(d->fd.n,d->leaf))return {};
    p->source=st;p->destDir=dt;p->expires=std::chrono::steady_clock::now()+std::chrono::seconds(60);p->plan=CopyPlan{source,destination,static_cast<std::uint64_t>(st.st_size)};return p->plan;
#else
    (void)source;(void)destination;return {};
#endif
}
std::optional<CopyPlan> BackupReview::prepareVerified(const std::string& source,const std::string& destination,const std::string& sha256){cancel();
#if defined(__linux__)
    if(!ordinary()||source==destination||!validDigest(sha256))return {};
    auto s=parent(source),d=parent(destination);if(!s||!d)return {};
    struct stat st{},dt{};Fd input=openRegular(*s,verifiedLimit);
    if(input.n<0||fstat(input.n,&st)||!validFile(st,verifiedLimit)||!st.st_size||!ownedDir(d->fd.n,dt)||(dt.st_mode&0777)!=0700||!absent(d->fd.n,d->leaf))return {};
    p->source=st;p->destDir=dt;p->expected=sha256;p->expires=std::chrono::steady_clock::now()+std::chrono::seconds(60);p->plan=CopyPlan{source,destination,static_cast<std::uint64_t>(st.st_size)};return p->plan;
#else
    (void)source;(void)destination;(void)sha256;return {};
#endif
}
std::optional<CopyPlan> BackupReview::prepareImage(const std::string& source,const std::string& destination,const std::string& sha256){cancel();
#if defined(__linux__)
    if(!ordinary()||source==destination||(!sha256.empty()&&!validDigest(sha256)))return {};
    auto s=parent(source),d=parent(destination);if(!s||!d)return {};
    struct stat st{},dt{};Fd input=openRegular(*s,imageLimit);
    if(input.n<0||fstat(input.n,&st)||!validFile(st,imageLimit)||!st.st_size||!offlineImage(st)||flock(input.n,LOCK_EX|LOCK_NB)||!ownedDir(d->fd.n,dt)||(dt.st_mode&0777)!=0700||!spaceFor(d->fd.n,static_cast<std::uint64_t>(st.st_size))||!absent(d->fd.n,d->leaf))return {};
    p->source=st;p->destDir=dt;p->expected=sha256;p->image=true;p->expires=std::chrono::steady_clock::now()+std::chrono::seconds(60);p->plan=CopyPlan{source,destination,static_cast<std::uint64_t>(st.st_size)};return p->plan;
#else
    (void)source;(void)destination;(void)sha256;return {};
#endif
}
CopyOutcome BackupReview::apply(const std::function<bool()>& cancelled){CopyOutcome out;out.message="Copy refused; no destination published.";
#if defined(__linux__)
    const auto stopped=[&]{return cancelled&&cancelled();};
    auto plan=std::move(p->plan);p->plan.reset();const auto expected=std::exchange(p->expected,{});const bool image=std::exchange(p->image,false);const bool privateDest=image||!expected.empty();const auto cap=image?imageLimit:expected.empty()?limit:verifiedLimit;if(stopped()||!ordinary()||!plan||std::chrono::steady_clock::now()>p->expires)return out;
    auto s=parent(plan->source),d=parent(plan->destination);if(!s||!d)return out;
    struct stat st{},dt{};Fd input=openRegular(*s,cap);if(input.n<0||fstat(input.n,&st)||!validFile(st,cap)||!same(st,p->source)||!ownedDir(d->fd.n,dt)||(privateDest&&(dt.st_mode&0777)!=0700)||dt.st_dev!=p->destDir.st_dev||dt.st_ino!=p->destDir.st_ino||!absent(d->fd.n,d->leaf))return out;
    if(image&&(!offlineImage(st)||flock(input.n,LOCK_EX|LOCK_NB)||!spaceFor(d->fd.n,plan->bytes)))return out;
    std::array<unsigned char,16> entropy{};if(getrandom(entropy.data(),entropy.size(),0)!=static_cast<ssize_t>(entropy.size()))return out;
    const auto name=".syspulse-copy-"+hex(entropy.data(),entropy.size());Fd temp(openat(d->fd.n,name.c_str(),O_RDWR|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600));if(temp.n<0)return out;
    struct Temp {int fd;int file;const std::string& name;~Temp(){struct stat a{},b{};if(fd>=0&&!fstat(file,&a)&&!fstatat(fd,name.c_str(),&b,AT_SYMLINK_NOFOLLOW)&&a.st_dev==b.st_dev&&a.st_ino==b.st_ino)unlinkat(fd,name.c_str(),0);}} cleanup{d->fd.n,temp.n,name};
    auto ctx=std::unique_ptr<EVP_MD_CTX,decltype(&EVP_MD_CTX_free)>(EVP_MD_CTX_new(),EVP_MD_CTX_free);if(!ctx||EVP_DigestInit_ex(ctx.get(),EVP_sha256(),nullptr)!=1)return out;
    std::array<unsigned char,65536> buf{};std::uint64_t total=0;for(;;){if(stopped())return out;auto n=read(input.n,buf.data(),buf.size());if(n<0&&errno==EINTR)continue;if(n<0)return out;if(!n)break;auto len=static_cast<std::size_t>(n);if(len>plan->bytes-total||!writeAll(temp.n,buf.data(),len)||EVP_DigestUpdate(ctx.get(),buf.data(),len)!=1)return out;total+=len;}
    struct stat finished{};if(total!=plan->bytes||fstat(input.n,&finished)||!same(st,finished)||!validFile(finished,cap)||fsync(temp.n))return out;
    struct stat readbackBefore{};if(fstat(temp.n,&readbackBefore)||!validFile(readbackBefore,cap)||static_cast<std::uint64_t>(readbackBefore.st_size)!=total)return out;
    std::array<unsigned char,EVP_MAX_MD_SIZE> digest{},copied{};unsigned n=0,m=0;if(EVP_DigestFinal_ex(ctx.get(),digest.data(),&n)!=1||n!=32||lseek(temp.n,0,SEEK_SET)<0||EVP_DigestInit_ex(ctx.get(),EVP_sha256(),nullptr)!=1)return out;
    std::uint64_t verified=0;for(;;){if(stopped())return out;auto got=read(temp.n,buf.data(),buf.size());if(got<0&&errno==EINTR)continue;if(got<0)return out;if(!got)break;auto len=static_cast<std::size_t>(got);if(len>total-verified||EVP_DigestUpdate(ctx.get(),buf.data(),len)!=1)return out;verified+=len;}
    struct stat readbackAfter{};if(fstat(temp.n,&readbackAfter)||!same(readbackBefore,readbackAfter))return out;
    if(verified!=total||EVP_DigestFinal_ex(ctx.get(),copied.data(),&m)!=1||m!=n||hex(digest.data(),n)!=hex(copied.data(),m))return out;
    if(!expected.empty()&&hex(digest.data(),n)!=expected){out.message="Expected SHA256 mismatch; no destination published.";return out;}
    // Verify the destination pathname still identifies the reviewed directory and the
    // temporary name still refers to the open file. linkat publishes without overwrite.
    auto current=parent(plan->destination);auto currentSource=parent(plan->source);struct stat now{},tempName{},tempFd{},sourceName{};
    if(stopped()||(image&&!offlineImage(st))||!currentSource||fstatat(currentSource->fd.n,currentSource->leaf.c_str(),&sourceName,AT_SYMLINK_NOFOLLOW)||!same(st,sourceName)||!validFile(sourceName,cap)||!current||!ownedDir(current->fd.n,now)||(privateDest&&(now.st_mode&0777)!=0700)||now.st_dev!=dt.st_dev||now.st_ino!=dt.st_ino||fstat(temp.n,&tempFd)||fstatat(d->fd.n,name.c_str(),&tempName,AT_SYMLINK_NOFOLLOW)||!same(tempName,tempFd)||!same(readbackAfter,tempFd)||!validFile(tempFd,cap)||linkat(d->fd.n,name.c_str(),d->fd.n,d->leaf.c_str(),0))return out;
    out.published=true;out.bytes=total;out.sha256=hex(digest.data(),n);const bool removed=unlinkat(d->fd.n,name.c_str(),0)==0;if(removed)cleanup.fd=-1;const bool synced=fsync(d->fd.n)==0;out.durable=removed&&synced;out.message=!removed?"Copy published; temporary name cleanup failed.":out.durable?"Verified copy created; original unchanged.":"Verified copy created; directory sync failed.";
#endif
    return out;}
int runImageBackup(const std::string& source,const std::string& destination,const std::string& expected,bool restore,std::istream& in,std::ostream& out,const std::function<bool()>& cancelled){
#if defined(__linux__)
    if((restore&&!validDigest(expected))||(!restore&&!expected.empty())){out<<"REFUSED: restore requires the independently retained lowercase SHA256.\n";return 2;}
    BackupReview review;auto plan=review.prepareImage(source,destination,expected);
    if(!plan){out<<"REFUSED: offline regular user-owned image, free space and a new name in a private 0700 directory required.\n";return 2;}
    out<<(restore?"Restore":"Back up")<<" offline image (regular file only).\nSource: "<<source<<"\nNEW destination: "<<destination<<"\nBytes: "<<plan->bytes<<"\n";
    if(restore)out<<"Expected SHA256: "<<expected<<"\n";
    out<<"Stop all VM and other writers first. Visible loop attachments refused; advisory locking cannot prove offline consistency. Use independent backup media. No physical disk writes or boot qualification.\nType "<<(restore?"RESTORE IMAGE":"BACKUP IMAGE")<<": "<<std::flush;
    const std::string token=restore?"RESTORE IMAGE\n":"BACKUP IMAGE\n";for(char c:token)if(in.get()!=c){out<<"Cancelled; no output published.\n";return 1;}
    auto result=review.apply(cancelled);out<<result.message<<"\n";if(result.published)out<<"Bytes: "<<result.bytes<<"\nSHA256: "<<result.sha256<<"\nRetain this digest separately; this is not verified system boot or filesystem consistency.\n";
    return result.published&&result.durable?0:4;
#else
    (void)source;(void)destination;(void)expected;(void)restore;(void)in;(void)out;(void)cancelled;return 2;
#endif
}
}
