// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/cloud_backup.hpp"
#if defined(__linux__) && !defined(SYSPULSE_CLOUD_TEST_TRANSPORT) && !defined(SYSPULSE_DIRECT_OAUTH)
#define SYSPULSE_DIRECT_OAUTH 1
#endif
#include <array>
#include <algorithm>
#include <cstdint>
#include <istream>
#include <ostream>
#include <memory>
#include <utility>
#include <vector>
#include <chrono>
#include <ctime>
#include <limits>
#include <cstdlib>
#include <thread>
#include <sstream>
#include <map>
#include <set>
#include <sys/file.h>
#if defined(__linux__)
#include <fcntl.h>
#include <dlfcn.h>
#include <unistd.h>
#include <sys/stat.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/crypto.h>
#include <openssl/hmac.h>
#include <cerrno>
#include <spawn.h>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <json-c/json.h>
#include <dirent.h>
#include <sys/syscall.h>
#include <linux/fs.h>
#include <zlib.h>
#ifdef SYSPULSE_DIRECT_OAUTH
#include <curl/curl.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <cstring>
#endif
#endif
namespace syspulse::native {
#ifdef SYSPULSE_CLOUD_TEST_TRANSPORT
bool fixtureCloudTransport(const std::vector<std::string>&,const std::function<bool(const unsigned char*,std::size_t)>&,const std::function<bool()>&);
#endif
bool validCloudRemote(std::string_view s){
    auto colon=s.find(':');if(colon==s.npos||colon<1||colon>48||s.size()>240)return false;
    auto part=[](std::string_view p){return !p.empty()&&p.size()<=80&&p!="."&&p!=".."&&p.front()!='-'&&std::all_of(p.begin(),p.end(),[](char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c=='.';});};
    if(!part(s.substr(0,colon)))return false;
    s.remove_prefix(colon+1);unsigned depth=0;
    while(!s.empty()){auto slash=s.find('/');if(++depth>8||!part(s.substr(0,slash)))return false;if(slash==s.npos)return true;s.remove_prefix(slash+1);}return false;
}
#if defined(__linux__)
namespace {
struct Fd{int n=-1;explicit Fd(int a=-1):n(a){}~Fd(){if(n>=0)close(n);}Fd(const Fd&)=delete;Fd& operator=(const Fd&)=delete;Fd(Fd&& x)noexcept:n(std::exchange(x.n,-1)){}Fd& operator=(Fd&& x)noexcept{if(this!=&x){if(n>=0)close(n);n=std::exchange(x.n,-1);}return *this;}};
constexpr std::uint64_t cap=256ULL*1024*1024; // existing single-file and legacy transport cap
constexpr std::uint64_t treeCap=1024ULL*1024*1024; // logical directory bytes
constexpr std::uint64_t treeCipherCap=treeCap+64ULL*1024*1024; // bounded serialized tree plus metadata
constexpr std::array<unsigned char,8> magic{'S','P','C','L','D','0','0','1'};
using Header=std::array<unsigned char,28>;using Hash=std::array<unsigned char,32>;
struct Key{std::array<unsigned char,32> bytes{};~Key(){OPENSSL_cleanse(bytes.data(),bytes.size());}};
bool ordinary(){return getuid()!=0&&getuid()==geteuid()&&getgid()==getegid();}
bool component(std::string_view p){return !p.empty()&&p.size()<=255&&p!="."&&p!=".."&&std::all_of(p.begin(),p.end(),[](unsigned char c){return c>=32&&c!=127;});}
struct Parent{Fd dir;std::string leaf;};
std::unique_ptr<Parent> parent(const std::string& path){if(path.size()<2||path.size()>4096||path.front()!='/')return {};Fd d(open("/",O_RDONLY|O_DIRECTORY|O_CLOEXEC));if(d.n<0)return {};std::size_t pos=1;for(unsigned i=0;i<128;++i){auto slash=path.find('/',pos);auto p=path.substr(pos,slash==path.npos?path.npos:slash-pos);if(!component(p))return {};if(slash==path.npos)return std::make_unique<Parent>(Parent{std::move(d),p});Fd next(openat(d.n,p.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));if(next.n<0)return {};d=std::move(next);pos=slash+1;}return {};}
bool privateDir(int fd){struct stat s{};return !fstat(fd,&s)&&S_ISDIR(s.st_mode)&&s.st_uid==getuid()&&(s.st_mode&0777)==0700;}
bool same(const struct stat& a,const struct stat& b){return a.st_dev==b.st_dev&&a.st_ino==b.st_ino&&a.st_uid==b.st_uid&&a.st_mode==b.st_mode&&a.st_nlink==b.st_nlink&&a.st_size==b.st_size&&a.st_mtim.tv_sec==b.st_mtim.tv_sec&&a.st_mtim.tv_nsec==b.st_mtim.tv_nsec&&a.st_ctim.tv_sec==b.st_ctim.tv_sec&&a.st_ctim.tv_nsec==b.st_ctim.tv_nsec;}
bool readAll(int fd,unsigned char* p,std::size_t n){while(n){auto r=read(fd,p,n);if(r<0&&errno==EINTR)continue;if(r<=0)return false;p+=r;n-=static_cast<std::size_t>(r);}return true;}
bool writeAll(int fd,const unsigned char* p,std::size_t n){while(n){auto r=write(fd,p,n);if(r<0&&errno==EINTR)continue;if(r<=0)return false;p+=r;n-=static_cast<std::size_t>(r);}return true;}
bool atEnd(int fd){unsigned char c;ssize_t r;do{r=read(fd,&c,1);}while(r<0&&errno==EINTR);return r==0;}
Fd input(const Parent& p,struct stat& st,std::uint64_t limit){Fd f(openat(p.dir.n,p.leaf.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC));if(f.n<0||fstat(f.n,&st)||!S_ISREG(st.st_mode)||st.st_uid!=getuid()||st.st_nlink!=1||st.st_size<0||static_cast<std::uint64_t>(st.st_size)>limit)return Fd{};return f;}
bool stable(int fd,const Parent& p,const struct stat& before){struct stat a{},b{};return !fstat(fd,&a)&&!fstatat(p.dir.n,p.leaf.c_str(),&b,AT_SYMLINK_NOFOLLOW)&&same(a,before)&&same(a,b);}
bool absent(const Parent& p){struct stat st{};return fstatat(p.dir.n,p.leaf.c_str(),&st,AT_SYMLINK_NOFOLLOW)<0&&errno==ENOENT;}
// Anonymous inode: no unauthenticated plaintext can be left behind after a crash.
Fd staging(const Parent& p){if(!privateDir(p.dir.n)||!absent(p))return Fd{};return Fd(openat(p.dir.n,".",O_TMPFILE|O_RDWR|O_CLOEXEC,0600));}
bool publish(const Parent& p,int fd){if(fchmod(fd,0600)||fsync(fd)||!privateDir(p.dir.n)||!absent(p))return false;const std::string proc="/proc/self/fd/"+std::to_string(fd);if(linkat(AT_FDCWD,proc.c_str(),p.dir.n,p.leaf.c_str(),AT_SYMLINK_FOLLOW))return false;return fsync(p.dir.n)==0;}
std::uint64_t length(const Header& h){std::uint64_t n=0;for(unsigned i=20;i<28;++i)n=(n<<8)|h[i];return n;}
using Cipher=std::unique_ptr<EVP_CIPHER_CTX,decltype(&EVP_CIPHER_CTX_free)>;
using Digest=std::unique_ptr<EVP_MD_CTX,decltype(&EVP_MD_CTX_free)>;
bool crypt(int src,int dst,const Key& k,std::uint64_t size,bool enc,Hash& digest,const std::function<bool()>& stop){
    if(lseek(src,0,SEEK_SET)<0)return false;
    Header h{};if(enc){if(size>treeCipherCap)return false;std::copy(magic.begin(),magic.end(),h.begin());if(RAND_bytes(h.data()+8,12)!=1)return false;for(int i=27;i>=20;--i){h[static_cast<std::size_t>(i)]=static_cast<unsigned char>(size&255);size>>=8;}size=length(h);if(!writeAll(dst,h.data(),h.size()))return false;}else{if(!readAll(src,h.data(),h.size())||!std::equal(magic.begin(),magic.end(),h.begin()))return false;auto n=length(h);if(n>treeCipherCap||size!=n+h.size()+16)return false;size=n;}
    Cipher c(EVP_CIPHER_CTX_new(),EVP_CIPHER_CTX_free);Digest md(EVP_MD_CTX_new(),EVP_MD_CTX_free);if(!c||!md||EVP_CipherInit_ex(c.get(),EVP_aes_256_gcm(),nullptr,k.bytes.data(),h.data()+8,enc?1:0)!=1||EVP_DigestInit_ex(md.get(),EVP_sha256(),nullptr)!=1)return false;
    int count=0;if(EVP_CipherUpdate(c.get(),nullptr,&count,h.data(),static_cast<int>(h.size()))!=1)return false;
    std::array<unsigned char,65536> in{};std::array<unsigned char,65552> out{};
    struct Clean{decltype(in)& a;decltype(out)& b;~Clean(){OPENSSL_cleanse(a.data(),a.size());OPENSSL_cleanse(b.data(),b.size());}}clean{in,out};
    while(size){if(stop&&stop())return false;auto n=static_cast<std::size_t>(std::min<std::uint64_t>(size,in.size()));if(!readAll(src,in.data(),n)||EVP_CipherUpdate(c.get(),out.data(),&count,in.data(),static_cast<int>(n))!=1||count!=static_cast<int>(n)||EVP_DigestUpdate(md.get(),enc?in.data():out.data(),n)!=1||(dst>=0&&!writeAll(dst,out.data(),n)))return false;size-=n;}
    std::array<unsigned char,16>tag{};if(!enc&&(!readAll(src,tag.data(),tag.size())||EVP_CIPHER_CTX_ctrl(c.get(),EVP_CTRL_GCM_SET_TAG,16,tag.data())!=1))return false;
    if(!atEnd(src)||(stop&&stop())||EVP_CipherFinal_ex(c.get(),out.data(),&count)!=1||count!=0)return false;
    if(enc&&(EVP_CIPHER_CTX_ctrl(c.get(),EVP_CTRL_GCM_GET_TAG,16,tag.data())!=1||!writeAll(dst,tag.data(),tag.size())))return false;
    unsigned int n=0;return EVP_DigestFinal_ex(md.get(),digest.data(),&n)==1&&n==digest.size();
}
// Bounded authenticated directory bundle. Included inside cloud_backup.cpp's Linux namespace.
constexpr std::size_t chunkSize=65536,windowSize=64,entryCap=2048;
constexpr std::array<unsigned char,8> treeMagic{'S','P','T','R','E','E','0','1'}, treeMagic2{'S','P','T','R','E','E','0','2'};
constexpr std::size_t literalCap=treeCap/chunkSize+entryCap;
struct DirStream{DIR* p=nullptr;explicit DirStream(int fd){int d=dup(fd);if(d>=0){p=fdopendir(d);if(!p)close(d);}}~DirStream(){if(p)closedir(p);}};
bool treePart(std::string_view s){return component(s)&&s.front()!='.'&&s.find('/')==s.npos;}
bool number(int fd,std::uint64_t x){std::array<unsigned char,8>b{};for(int i=7;i>=0;--i){b[static_cast<std::size_t>(i)]=x&255;x>>=8;}return writeAll(fd,b.data(),b.size());}
bool number(int fd,std::uint64_t& x,bool){std::array<unsigned char,8>b{};if(!readAll(fd,b.data(),b.size()))return false;x=0;for(auto c:b)x=(x<<8)|c;return true;}
bool dirInfo(int fd,struct stat& s){return !fstat(fd,&s)&&S_ISDIR(s.st_mode)&&s.st_uid==getuid()&&!(s.st_mode&0022);}
bool ancestor(int fd,const struct stat& root){Fd d(dup(fd));for(unsigned i=0;i<128&&d.n>=0;++i){struct stat a{},b{};if(fstat(d.n,&a))return true;if(a.st_dev==root.st_dev&&a.st_ino==root.st_ino)return true;Fd next(openat(d.n,"..",O_DIRECTORY|O_RDONLY|O_NOFOLLOW|O_CLOEXEC));if(next.n<0||fstat(next.n,&b))return true;if(a.st_dev==b.st_dev&&a.st_ino==b.st_ino)return false;d=std::move(next);}return true;}
struct Window{std::vector<std::vector<unsigned char>> slots;std::size_t pos=0;~Window(){for(auto& s:slots)OPENSSL_cleanse(s.data(),s.size());}void add(const std::vector<unsigned char>& s){if(slots.size()<windowSize)slots.push_back(s);else{OPENSSL_cleanse(slots[pos].data(),slots[pos].size());slots[pos]=s;}pos=(pos+1)%windowSize;}};
// Global references point only to previously emitted literals. Index stores
// offsets, lengths and hashes, not an unbounded plaintext cache.
struct Literal{off_t offset;std::size_t size;};
struct TreeState{int bundle;dev_t dev;std::uint64_t total=0;std::size_t entries=0;Window window;const std::function<bool()>& stop;struct stat key{};std::vector<std::pair<std::string,struct stat>> inventory{};std::vector<Literal> literals{};std::map<Hash,std::size_t> global{};bool extended=false;bool stopped()const{return stop&&stop();}};
bool literalBytes(int fd,unsigned char kind,std::uint64_t n,std::size_t size,std::vector<unsigned char>& b){
    if(n==0||n>chunkSize||kind>1)return false;
    b.resize(size);
    if(kind==0)return n==size&&readAll(fd,b.data(),size);
    if(n>=size)return false;
    std::vector<unsigned char> z(static_cast<std::size_t>(n));
    if(!readAll(fd,z.data(),z.size())){OPENSSL_cleanse(z.data(),z.size());return false;}
    uLongf len=size;uLong consumed=static_cast<uLong>(n);
    auto rc=uncompress2(b.data(),&len,z.data(),&consumed);OPENSSL_cleanse(z.data(),z.size());
    return rc==Z_OK&&len==size&&consumed==n;
}
bool resolveLiteral(TreeState& t,std::uint64_t id,std::size_t size,std::vector<unsigned char>& b){
    if(id>=t.literals.size()||t.literals[id].size!=size)return false;
    const auto here=lseek(t.bundle,0,SEEK_CUR),offset=t.literals[id].offset;
    if(here<0||offset<0||offset>=here||lseek(t.bundle,offset,SEEK_SET)!=offset)return false;
    unsigned char kind=0;std::uint64_t n=0;
    const bool ok=readAll(t.bundle,&kind,1)&&number(t.bundle,n,true)&&literalBytes(t.bundle,kind,n,size,b);
    return lseek(t.bundle,here,SEEK_SET)==here&&ok;
}
bool writeChunk(TreeState& t,const std::vector<unsigned char>& b){
    for(std::size_t i=0;i<t.window.slots.size();++i)if(t.window.slots[i]==b){unsigned char kind=2;return writeAll(t.bundle,&kind,1)&&number(t.bundle,i);}
    Hash hash{};unsigned int len=0;
    if(EVP_Digest(b.data(),b.size(),hash.data(),&len,EVP_sha256(),nullptr)!=1||len!=hash.size())return false;
    auto found=t.global.find(hash);
    if(found!=t.global.end()&&t.literals[found->second].size==b.size()){
        std::vector<unsigned char> prior;const bool read=resolveLiteral(t,found->second,b.size(),prior);
        const bool equal=read&&prior==b;OPENSSL_cleanse(prior.data(),prior.size());
        if(!read)return false;
        if(equal){unsigned char kind=3;t.extended=true;return writeAll(t.bundle,&kind,1)&&number(t.bundle,found->second);}
    }
    const auto offset=lseek(t.bundle,0,SEEK_CUR);
    if(offset<0||t.literals.size()>=literalCap)return false;
    std::vector<unsigned char> z(compressBound(static_cast<uLong>(b.size())));uLongf n=z.size();
    if(compress2(z.data(),&n,b.data(),static_cast<uLong>(b.size()),Z_BEST_SPEED)!=Z_OK){OPENSSL_cleanse(z.data(),z.size());return false;}
    const bool compressed=n<b.size();unsigned char kind=compressed?1:0;
    const bool ok=writeAll(t.bundle,&kind,1)&&number(t.bundle,compressed?n:b.size())&&writeAll(t.bundle,compressed?z.data():b.data(),compressed?n:b.size());
    OPENSSL_cleanse(z.data(),z.size());
    if(ok){t.global.emplace(hash,t.literals.size());t.literals.push_back({offset,b.size()});t.window.add(b);}return ok;
}
bool packTree(TreeState& t,int fd,const std::string& prefix,unsigned depth){struct stat before{},after{};if(depth>32||!dirInfo(fd,before)||before.st_dev!=t.dev||t.stopped())return false;DirStream ds(fd);if(!ds.p)return false;std::vector<std::string> names;errno=0;while(auto* e=readdir(ds.p)){std::string n=e->d_name;if(n=="."||n=="..")continue;if(!treePart(n)||names.size()>=entryCap)return false;names.push_back(n);errno=0;}if(errno)return false;std::sort(names.begin(),names.end());for(const auto& n:names){if(t.stopped()||++t.entries>entryCap)return false;const auto path=prefix.empty()?n:prefix+"/"+n;if(path.size()>2048)return false;struct stat st{},live{};if(fstatat(fd,n.c_str(),&st,AT_SYMLINK_NOFOLLOW)||st.st_uid!=getuid()||st.st_dev!=t.dev||(st.st_mode&0022)||(st.st_dev==t.key.st_dev&&st.st_ino==t.key.st_ino)||(!S_ISDIR(st.st_mode)&&!S_ISREG(st.st_mode)))return false;const bool isDir=S_ISDIR(st.st_mode);if(!isDir&&(st.st_nlink!=1||st.st_size<0||static_cast<std::uint64_t>(st.st_size)>treeCap-t.total))return false;Fd child(openat(fd,n.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC|(isDir?O_DIRECTORY:0)));if(child.n<0||fstat(child.n,&live)||!same(live,st))return false;t.inventory.emplace_back(path,st);unsigned char kind=isDir?1:2;if(!writeAll(t.bundle,&kind,1)||!number(t.bundle,path.size())||!writeAll(t.bundle,reinterpret_cast<const unsigned char*>(path.data()),path.size()))return false;if(isDir){if(!packTree(t,child.n,path,depth+1))return false;}else{auto left=static_cast<std::uint64_t>(st.st_size);t.total+=left;if(!number(t.bundle,left))return false;while(left){if(t.stopped())return false;std::vector<unsigned char> b(static_cast<std::size_t>(std::min<std::uint64_t>(left,chunkSize)));const bool ok=readAll(child.n,b.data(),b.size())&&writeChunk(t,b);left-=b.size();OPENSSL_cleanse(b.data(),b.size());if(!ok)return false;}if(!atEnd(child.n))return false;}if(fstat(child.n,&live)||fstatat(fd,n.c_str(),&after,AT_SYMLINK_NOFOLLOW)||!same(live,st)||!same(live,after))return false;}
return !fstat(fd,&after)&&same(before,after);}
// Resolve only a child path relative to the new, private restore root.
std::unique_ptr<Parent> treeParent(int root,std::string_view s,bool privateOnly=true){Fd d(dup(root));if(d.n<0||s.empty()||s.size()>2048)return {};for(unsigned i=0;i<33;++i){auto slash=s.find('/');auto part=s.substr(0,slash);if(!treePart(part))return {};std::string p(part);if(slash==s.npos)return std::make_unique<Parent>(Parent{std::move(d),p});Fd next(openat(d.n,p.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));struct stat st{};if(next.n<0||(privateOnly?!privateDir(next.n):!dirInfo(next.n,st)))return {};d=std::move(next);s.remove_prefix(slash+1);}return {};}
bool unchangedTree(TreeState& t,int root){for(const auto& e:t.inventory){if(t.stopped())return false;auto p=treeParent(root,e.first,false);struct stat now{};if(!p||fstatat(p->dir.n,p->leaf.c_str(),&now,AT_SYMLINK_NOFOLLOW)||!same(now,e.second))return false;}return true;}
bool readChunk(TreeState& t,std::size_t size,std::vector<unsigned char>& b){
    const auto offset=lseek(t.bundle,0,SEEK_CUR);unsigned char kind=0;std::uint64_t n=0;
    if(offset<0||!readAll(t.bundle,&kind,1)||!number(t.bundle,n,true))return false;
    if(kind==2){if(n>=t.window.slots.size()||t.window.slots[n].size()!=size)return false;b=t.window.slots[n];return true;}
    if(kind==3)return t.extended&&resolveLiteral(t,n,size,b);
    if(t.literals.size()>=literalCap||!literalBytes(t.bundle,kind,n,size,b))return false;
    t.literals.push_back({offset,size});t.window.add(b);return true;
}
// One parser for restoration and verification. In verification mode no named
// plaintext is created; the same path, hierarchy and chunk constraints apply.
bool unpackTree(TreeState& t,int root){
    if(lseek(t.bundle,0,SEEK_SET)<0)return false;
    std::array<unsigned char,8> h{};
    if(!readAll(t.bundle,h.data(),h.size())||(h!=treeMagic&&h!=treeMagic2))return false;
    t.extended=h==treeMagic2;
    std::map<std::string,bool> seen;
    for(;;){
        unsigned char kind=0;
        if(t.stopped()||!readAll(t.bundle,&kind,1))return false;
        if(kind==0)return atEnd(t.bundle)&&(root<0||!fsync(root));
        if((kind!=1&&kind!=2)||++t.entries>entryCap)return false;
        std::uint64_t n=0;
        if(!number(t.bundle,n,true)||n==0||n>2048)return false;
        std::string path(static_cast<std::size_t>(n),'\0');
        if(!readAll(t.bundle,reinterpret_cast<unsigned char*>(path.data()),path.size()))return false;
        std::string_view parts(path);unsigned depth=0;
        for(;;){auto slash=parts.find('/');if(++depth>33||!treePart(parts.substr(0,slash)))return false;if(slash==parts.npos)break;parts.remove_prefix(slash+1);}
        const auto slash=path.rfind('/');
        if(slash!=path.npos){auto it=seen.find(path.substr(0,slash));if(it==seen.end()||!it->second)return false;}
        if(!seen.emplace(path,kind==1).second)return false;
        auto p=root<0?nullptr:treeParent(root,path);
        if(root>=0&&(!p||!absent(*p)))return false;
        if(kind==1){if(p&&(mkdirat(p->dir.n,p->leaf.c_str(),0700)||fsync(p->dir.n)))return false;continue;}
        if(!number(t.bundle,n,true)||n>treeCap-t.total)return false;
        t.total+=n;const auto fileSize=n;
        Fd f(p?openat(p->dir.n,p->leaf.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600):-1);
        if(p&&f.n<0)return false;
        while(n){
            if(t.stopped())return false;
            auto size=static_cast<std::size_t>(std::min<std::uint64_t>(n,chunkSize));
            std::vector<unsigned char>b;
            // Preserve zero ranges as sparse holes; authenticated bytes and logical size stay identical.
            bool ok=readChunk(t,size,b);
            if(ok&&p){if(std::all_of(b.begin(),b.end(),[](unsigned char v){return v==0;}))ok=lseek(f.n,static_cast<off_t>(size),SEEK_CUR)>=0;else ok=writeAll(f.n,b.data(),b.size());}
            OPENSSL_cleanse(b.data(),b.size());if(!ok)return false;n-=size;
        }
        if(p&&(ftruncate(f.n,static_cast<off_t>(fileSize))||fsync(f.n)||fsync(p->dir.n)))return false;
    }
}
// Only a newly created private staging tree is cleaned up, by descriptor, never a user path.
void clearTree(int fd,unsigned depth){if(depth>33)return;DirStream ds(fd);if(!ds.p)return;while(auto* e=readdir(ds.p)){std::string n=e->d_name;if(n=="."||n=="..")continue;Fd child(openat(fd,n.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));if(child.n>=0){clearTree(child.n,depth+1);unlinkat(fd,n.c_str(),AT_REMOVEDIR);}else unlinkat(fd,n.c_str(),0);}}
std::string digestFile(int fd,std::uint64_t bytes,const std::function<bool()>& stop={});
struct TreeStage{const Parent& dest;std::string name;Fd fd;bool committed=false;explicit TreeStage(const Parent& p):dest(p){}~TreeStage(){if(!committed&&fd.n>=0){struct stat a{},b{};if(!fstat(fd.n,&a)&&!fstatat(dest.dir.n,name.c_str(),&b,AT_SYMLINK_NOFOLLOW)&&a.st_dev==b.st_dev&&a.st_ino==b.st_ino){clearTree(fd.n,0);unlinkat(dest.dir.n,name.c_str(),AT_REMOVEDIR);}}}bool make(){std::array<unsigned char,16>b{};if(RAND_bytes(b.data(),b.size())!=1)return false;const char* digits="0123456789abcdef";name=".syspulse-tree-";for(auto c:b){name+=digits[c>>4];name+=digits[c&15];}if(mkdirat(dest.dir.n,name.c_str(),0700))return false;fd=Fd(openat(dest.dir.n,name.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));return fd.n>=0&&privateDir(fd.n);}bool publishTree(){struct stat a{},b{};if(!privateDir(dest.dir.n)||!absent(dest)||fstat(fd.n,&a)||fstatat(dest.dir.n,name.c_str(),&b,AT_SYMLINK_NOFOLLOW)||!same(a,b)||fsync(fd.n))return false;if(syscall(SYS_renameat2,dest.dir.n,name.c_str(),dest.dir.n,dest.leaf.c_str(),RENAME_NOREPLACE))return false;committed=true;return fsync(dest.dir.n)==0;}};
}
#endif
int runCloudBackup(CloudBackupAction action,const std::string& source,const std::string& key,const std::string& dest,std::istream& in,std::ostream& out,const std::function<bool()>& cancelled){
#if defined(__linux__)
    auto refuse=[&]{out<<"REFUSED: unsafe path, unsupported private staging, changed input, wrong key, authentication failure or cancelled operation. No verified success claimed.\n";return 4;};
    if(!ordinary()||(cancelled&&cancelled()))return refuse();
    auto kp=parent(key);if(!kp||!privateDir(kp->dir.n))return refuse();Key secret;
    if(action==CloudBackupAction::CreateKey){auto fd=staging(*kp);if(fd.n<0)return refuse();out<<"New key location: "<<key<<"\nGenerate a new private 256-bit backup recovery key. Keep a separate secure copy; loss means data loss. Type CREATE KEY\n"<<std::flush;std::string s;if(!std::getline(in,s)||s!="CREATE KEY"||(cancelled&&cancelled()))return 2;if(RAND_bytes(secret.bytes.data(),32)!=1||!writeAll(fd.n,secret.bytes.data(),32)||!publish(*kp,fd.n))return refuse();out<<"Created private recovery key. Never upload it with the archive.\n";return 0;}
    struct stat ks{},ss{};auto kf=input(*kp,ks,32);if(kf.n<0||(ks.st_mode&0777)!=0600||ks.st_size!=32||!readAll(kf.n,secret.bytes.data(),32)||!atEnd(kf.n)||!stable(kf.n,*kp,ks))return refuse();
    auto sp=parent(source);if(!sp)return refuse();const bool seal=action==CloudBackupAction::Seal;auto sf=input(*sp,ss,action==CloudBackupAction::Verify?treeCipherCap+44:cap+(seal?0:44));if(sf.n<0||(ks.st_dev==ss.st_dev&&ks.st_ino==ss.st_ino))return refuse();
    const bool verify=action==CloudBackupAction::Verify;auto dp=verify?nullptr:parent(dest);if(!verify&&(!dp||!privateDir(dp->dir.n)||!absent(*dp)))return refuse();
    out<<"Selected input: "<<source<<"\nRecovery key file: "<<key<<"\n";if(!verify)out<<"New destination: "<<dest<<"\n";out<<(seal?"Encrypt selected regular file locally; no upload. Type SEAL FILE\n":verify?"Authenticate encrypted file; no restore or upload. Type VERIFY FILE\n":"Restore authenticated bytes into a NEW private file. Type RESTORE FILE\n")<<std::flush;std::string answer;if(!std::getline(in,answer)||answer!=(seal?"SEAL FILE":verify?"VERIFY FILE":"RESTORE FILE")||(cancelled&&cancelled()))return 2;
    Fd fd=verify?Fd{}:staging(*dp);if(!verify&&fd.n<0)return refuse();Hash hash{},check{};if(!crypt(sf.n,fd.n,secret,static_cast<std::uint64_t>(ss.st_size),seal,hash,cancelled))return refuse();
    if(seal&&(!crypt(fd.n,-1,secret,static_cast<std::uint64_t>(ss.st_size)+44,false,check,cancelled)||CRYPTO_memcmp(hash.data(),check.data(),hash.size())))return refuse();
    if(!stable(sf.n,*sp,ss)||!stable(kf.n,*kp,ks)||(cancelled&&cancelled())||(!verify&&!publish(*dp,fd.n)))return refuse();
    out<<(seal?"Verified authenticated encrypted snapshot published. No network used.":verify?"Archive authentication verified. No plaintext published.":"Authenticated recovery file published. No live overwrite.")<<'\n';return 0;
#else
    (void)action;(void)source;(void)key;(void)dest;(void)in;(void)cancelled;out<<"Cloud backup foundation unavailable on this OS.\n";return 4;
#endif
}


static int runCloudTreePinned(bool seal,const std::string& source,const std::string& key,const std::string& dest,std::istream& in,std::ostream& out,const std::function<bool()>& cancelled,const std::string& expectedHash,const std::string& expectedKeyHash,const std::string& previousBundleDigest={}){
#if defined(__linux__)
    auto refuse=[&]{out<<"Directory backup refused or not verified; no successful publication claimed.\n";return 4;};
    if(!ordinary()||(cancelled&&cancelled()))return refuse();
    auto kp=parent(key),sp=parent(source),dp=parent(dest);if(!kp||!sp||!dp||!privateDir(kp->dir.n)||!privateDir(dp->dir.n)||!absent(*dp))return refuse();
    struct stat ks{},ss{};Key secret;auto kf=input(*kp,ks,32);if(kf.n<0||(ks.st_mode&0777)!=0600||ks.st_size!=32||!readAll(kf.n,secret.bytes.data(),32)||!atEnd(kf.n)||!stable(kf.n,*kp,ks))return refuse();
    Fd src=seal?Fd(openat(sp->dir.n,sp->leaf.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC)):input(*sp,ss,treeCipherCap+44);
    if(src.n<0)return refuse();
    if(!expectedHash.empty()&&(seal||digestFile(src.n,static_cast<std::uint64_t>(ss.st_size))!=expectedHash||!stable(src.n,*sp,ss)))return refuse();
    if(!expectedKeyHash.empty()&&(digestFile(kf.n,32)!=expectedKeyHash||!stable(kf.n,*kp,ks)))return refuse();
    if(seal){if(!dirInfo(src.n,ss)||ancestor(kp->dir.n,ss)||ancestor(dp->dir.n,ss))return refuse();}else if(ks.st_ino==ss.st_ino&&ks.st_dev==ss.st_dev)return refuse();
    out<<(seal?"Encrypt selected directory tree (non-hidden regular files only; hidden, unsafe, special or changing entries refuse the whole backup). Distant duplicates may require the R136-or-newer recovery engine. Type SEAL TREE\n":"Restore authenticated directory archive to a NEW private directory; no overwrite. Type RESTORE TREE\n")<<std::flush;
    std::string answer;if(!std::getline(in,answer)||answer!=(seal?"SEAL TREE":"RESTORE TREE")||(cancelled&&cancelled()))return 2;
    Fd bundle(openat(dp->dir.n,".",O_TMPFILE|O_RDWR|O_CLOEXEC,0600));if(bundle.n<0)return refuse();Hash digest{},check{};
    TreeState t{bundle.n,ss.st_dev,0,0,{},cancelled,ks,{}};
    if(seal){unsigned char end=0;if(!writeAll(bundle.n,treeMagic.data(),treeMagic.size())||!packTree(t,src.n,"",0)||!writeAll(bundle.n,&end,1))return refuse();if(t.extended&&pwrite(bundle.n,treeMagic2.data(),treeMagic2.size(),0)!=static_cast<ssize_t>(treeMagic2.size()))return refuse();struct stat bs{};if(fstat(bundle.n,&bs)||bs.st_size<0||static_cast<std::uint64_t>(bs.st_size)>treeCipherCap)return refuse();if(!previousBundleDigest.empty()){
        const auto current=digestFile(bundle.n,static_cast<std::uint64_t>(bs.st_size),cancelled);
        if(current.empty())return refuse();
        if(current==previousBundleDigest){
            if(!unchangedTree(t,src.n)||!stable(src.n,*sp,ss)||!stable(kf.n,*kp,ks)||!absent(*dp)||(cancelled&&cancelled()))return refuse();
            return 10; // internal: authenticated prior bundle has identical serialized content
        }
    }
    auto enc=staging(*dp);if(enc.n<0||!crypt(bundle.n,enc.n,secret,static_cast<std::uint64_t>(bs.st_size),true,digest,cancelled)||!crypt(enc.n,-1,secret,static_cast<std::uint64_t>(bs.st_size)+44,false,check,cancelled)||CRYPTO_memcmp(digest.data(),check.data(),digest.size())||!unchangedTree(t,src.n)||!stable(src.n,*sp,ss)||!stable(kf.n,*kp,ks)||(cancelled&&cancelled())||!publish(*dp,enc.n))return refuse();}
    else{if(!crypt(src.n,bundle.n,secret,static_cast<std::uint64_t>(ss.st_size),false,digest,cancelled)||!stable(src.n,*sp,ss)||!stable(kf.n,*kp,ks))return refuse();TreeStage stage(*dp);if(!stage.make()||!unpackTree(t,stage.fd.n)||!stable(src.n,*sp,ss)||!stable(kf.n,*kp,ks)||(cancelled&&cancelled())||!stage.publishTree())return refuse();}
    out<<"Verified directory "<<(seal?"archive":"restoration")<<": "<<t.entries<<" entries, "<<t.total<<" logical bytes. Metadata reset to private permissions; no network used.\n";return 0;
#else
    (void)seal;(void)source;(void)key;(void)dest;(void)in;(void)cancelled;(void)expectedHash;(void)expectedKeyHash;(void)previousBundleDigest;out<<"Unavailable on this OS.\n";return 4;
#endif
}

int runCloudTree(bool seal,const std::string& source,const std::string& key,const std::string& dest,std::istream& in,std::ostream& out,const std::function<bool()>& cancelled){return runCloudTreePinned(seal,source,key,dest,in,out,cancelled,{},{});}

#if defined(__linux__)
namespace {
using Json=std::unique_ptr<json_object,decltype(&json_object_put)>;
Json parseJson(std::string_view s){Json empty(nullptr,json_object_put);if(s.empty()||s.size()>65536)return empty;auto* tok=json_tokener_new_ex(12);if(!tok)return empty;json_tokener_set_flags(tok,JSON_TOKENER_STRICT);auto* v=json_tokener_parse_ex(tok,s.data(),static_cast<int>(s.size()));auto end=json_tokener_get_parse_end(tok);auto err=json_tokener_get_error(tok);json_tokener_free(tok);if(err!=json_tokener_success||end!=s.size()){if(v)json_object_put(v);return empty;}return Json(v,json_object_put);}
std::string field(json_object* obj,const char* name){json_object* v=nullptr;if(!obj||!json_object_object_get_ex(obj,name,&v)||!json_object_is_type(v,json_type_string))return {};return std::string(json_object_get_string(v),static_cast<std::size_t>(json_object_get_string_len(v)));}
bool trusted(const char* path){
#ifdef SYSPULSE_CLOUD_TEST_TRANSPORT
    return std::string_view(path)=="/usr/bin/rclone"||std::string_view(path)=="/usr/bin/secret-tool";
#else
    struct stat st{};return !lstat(path,&st)&&S_ISREG(st.st_mode)&&st.st_uid==0&&!(st.st_mode&0022)&&(st.st_mode&0111);
#endif
}
using Receive=std::function<bool(const unsigned char*,std::size_t)>;
bool cloudAdapterAvailable(){
#ifdef SYSPULSE_CLOUD_TEST_TRANSPORT
    return trusted("/usr/bin/rclone");
#else
    return ordinary()&&trusted("/usr/bin/bash");
#endif
}
#if !defined(SYSPULSE_CLOUD_TEST_TRANSPORT)
constexpr const char* cloudAdapterScript=
#include "cloud_adapter_script.inc"
;
#endif
// Child receives no inherited RCLONE_* variables, proxy settings, or credentials. stdout is bounded by caller; stderr never exported.
bool rclone(std::vector<std::string> args,const Receive& receive,const std::function<bool()>& stop,bool browser=false){
    if(!cloudAdapterAvailable()||(stop&&stop()))return false;
#ifdef SYSPULSE_CLOUD_TEST_TRANSPORT
    (void)browser;return fixtureCloudTransport(args,receive,stop);
#else
    const bool maintenance=!args.empty()&&args.front()=="--syspulse-adapter";
    if(maintenance){if(args.size()!=2)return false;args.erase(args.begin());}else {if(!trusted("/usr/bin/secret-tool"))return false;args.insert(args.begin(),"exec");}
    std::vector<char*> argv{const_cast<char*>("/usr/bin/bash"),const_cast<char*>("--noprofile"),const_cast<char*>("--norc"),const_cast<char*>("-c"),const_cast<char*>(cloudAdapterScript),const_cast<char*>("syspulse-cloud-adapter")};for(auto& x:args)argv.push_back(x.data());argv.push_back(nullptr);
    std::vector<std::string> vars{"PATH=/usr/bin:/bin","LC_ALL=C"};for(const char* n:{"HOME","XDG_RUNTIME_DIR","DBUS_SESSION_BUS_ADDRESS"})if(auto* v=std::getenv(n))vars.emplace_back(std::string(n)+"="+v);
    if(browser)for(const char* n:{"DISPLAY","WAYLAND_DISPLAY","XAUTHORITY","XDG_CURRENT_DESKTOP","XDG_SESSION_TYPE"})if(auto* v=std::getenv(n))vars.emplace_back(std::string(n)+"="+v);
    std::vector<char*> env;for(auto& v:vars)env.push_back(v.data());env.push_back(nullptr);
    int pipes[2];if(pipe2(pipes,O_CLOEXEC))return false;Fd rd(pipes[0]),wr(pipes[1]);if(rd.n<3||wr.n<3)return false;auto flags=fcntl(rd.n,F_GETFL);if(flags<0||fcntl(rd.n,F_SETFL,flags|O_NONBLOCK))return false;
    posix_spawn_file_actions_t fa;posix_spawnattr_t attr;if(posix_spawn_file_actions_init(&fa))return false;if(posix_spawnattr_init(&attr)){posix_spawn_file_actions_destroy(&fa);return false;}
    int rc=posix_spawn_file_actions_addopen(&fa,0,"/dev/null",O_RDONLY,0);if(!rc)rc=posix_spawn_file_actions_adddup2(&fa,wr.n,1);if(!rc)rc=posix_spawn_file_actions_addopen(&fa,2,"/dev/null",O_WRONLY,0);if(!rc)rc=posix_spawn_file_actions_addclosefrom_np(&fa,3);if(!rc)rc=posix_spawnattr_setflags(&attr,POSIX_SPAWN_SETPGROUP);if(!rc)rc=posix_spawnattr_setpgroup(&attr,0);
    pid_t pid=-1;if(!rc)rc=posix_spawn(&pid,"/usr/bin/bash",&fa,&attr,argv.data(),env.data());posix_spawn_file_actions_destroy(&fa);posix_spawnattr_destroy(&attr);wr=Fd{};if(rc)return false;
    bool ok=true,eof=false,exited=false;int status=0;auto deadline=std::chrono::steady_clock::now()+std::chrono::minutes(15);std::array<unsigned char,65536> b{};
    while(!exited||!eof){if((stop&&stop())||std::chrono::steady_clock::now()>=deadline){ok=false;break;}if(!eof){pollfd p{rd.n,POLLIN|POLLHUP,0};int r=poll(&p,1,100);if(r<0&&errno!=EINTR){ok=false;break;}if(r>0){auto n=read(rd.n,b.data(),b.size());if(n==0)eof=true;else if(n>0){const bool accepted=receive(b.data(),static_cast<std::size_t>(n));if(browser)OPENSSL_cleanse(b.data(),static_cast<std::size_t>(n));if(!accepted){ok=false;break;}}else if(errno!=EINTR&&errno!=EAGAIN){ok=false;break;}}}else std::this_thread::sleep_for(std::chrono::milliseconds(20));if(!exited){auto w=waitpid(pid,&status,WNOHANG);if(w==pid)exited=true;else if(w<0&&errno!=EINTR){ok=false;break;}}}
    if(!ok){kill(-pid,SIGKILL);if(!exited)while(waitpid(pid,&status,0)<0&&errno==EINTR){}return false;}return exited&&WIFEXITED(status)&&WEXITSTATUS(status)==0;
#endif
}
std::string hex(const unsigned char* p,std::size_t n){const char* d="0123456789abcdef";std::string s;for(std::size_t i=0;i<n;++i){s+=d[p[i]>>4];s+=d[p[i]&15];}return s;}
bool validHash(std::string_view s){return s.size()==64&&std::all_of(s.begin(),s.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');});}
std::string digestFile(int fd,std::uint64_t bytes,const std::function<bool()>& stop){if(lseek(fd,0,SEEK_SET)<0)return {};Digest md(EVP_MD_CTX_new(),EVP_MD_CTX_free);if(!md||EVP_DigestInit_ex(md.get(),EVP_sha256(),nullptr)!=1)return {};std::array<unsigned char,65536>b{};struct CleanDigest{decltype(b)& bytes;~CleanDigest(){OPENSSL_cleanse(bytes.data(),bytes.size());}} clean{b};while(bytes){if(stop&&stop())return {};auto n=static_cast<std::size_t>(std::min<std::uint64_t>(bytes,b.size()));if(!readAll(fd,b.data(),n)||EVP_DigestUpdate(md.get(),b.data(),n)!=1)return {};bytes-=n;}Hash h{};unsigned n=0;if(!atEnd(fd)||EVP_DigestFinal_ex(md.get(),h.data(),&n)!=1||n!=h.size())return {};return hex(h.data(),h.size());}
// Bounded streaming readback; expected ciphertext was authenticated locally.
enum class Readback { Match, NoResponse, Invalid };
Readback readback(const std::function<bool(std::vector<std::string>,const Receive&)>& invoke,const std::string& object,const std::string& expected,std::uint64_t bytes){
    Digest md(EVP_MD_CTX_new(),EVP_MD_CTX_free);if(!md||EVP_DigestInit_ex(md.get(),EVP_sha256(),nullptr)!=1)return Readback::Invalid;
    std::uint64_t received=0;bool bad=false;
    auto store=[&](const unsigned char* data,std::size_t n){if(n>bytes-received||EVP_DigestUpdate(md.get(),data,n)!=1){bad=true;return false;}received+=n;return true;};
    if(!invoke({"cat",object},store))return !received&&!bad?Readback::NoResponse:Readback::Invalid;
    Hash h{};unsigned len=0;if(bad||received!=bytes||EVP_DigestFinal_ex(md.get(),h.data(),&len)!=1||len!=h.size()||hex(h.data(),h.size())!=expected)return Readback::Invalid;
    return Readback::Match;
}
bool configPrivate(const std::string& path){
    auto p=parent(path);if(!p||!privateDir(p->dir.n))return false;struct stat s{};auto f=input(*p,s,1024*1024);if(f.n<0||(s.st_mode&0777)!=0600||s.st_size<32)return false;
    const auto size=static_cast<std::size_t>(std::min<off_t>(s.st_size,4096));std::array<unsigned char,4096>b{};if(!readAll(f.n,b.data(),size))return false;
    std::string_view h(reinterpret_cast<const char*>(b.data()),size);while(!h.empty()){auto end=h.find('\n');if(end==h.npos)return false;auto line=h.substr(0,end);h.remove_prefix(end+1);while(!line.empty()&&(line.front()==' '||line.front()=='\t'||line.front()=='\r'))line.remove_prefix(1);while(!line.empty()&&(line.back()==' '||line.back()=='\t'||line.back()=='\r'))line.remove_suffix(1);if(line.empty()||line.front()=='#'||line.front()==';')continue;return line=="RCLONE_ENCRYPT_V0:";}return false;
}
std::string configDigest(const std::string& path){
    if(!configPrivate(path))return {};
    auto p=parent(path);if(!p||!privateDir(p->dir.n))return {};
    struct stat st{};auto f=input(*p,st,1024*1024);
    if(f.n<0||(st.st_mode&0777)!=0600)return {};
    auto hash=digestFile(f.n,static_cast<std::uint64_t>(st.st_size));
    return stable(f.n,*p,st)&&configPrivate(path)?hash:std::string{};
}
// rclone 1.60 (Mint-era) has listremotes --long, but not JSON/encryption-check.
// All RCLONE environment overrides are stripped. A successful listing of the
// strictly encrypted config must contain exactly one matching named direct backend.
bool providerListingImpl(std::string_view listing,std::string_view alias){
    if(listing.empty()||listing.size()>65536)return false;
    std::istringstream stream{std::string(listing)};std::string line;unsigned matches=0;while(std::getline(stream,line)){std::istringstream row(line);std::string name,type;if(!(row>>name>>type))continue;if(name!=std::string(alias)+":")continue;if(type!="drive"&&type!="dropbox"&&type!="pcloud"&&type!="onedrive"&&type!="box")return false;++matches;}return matches==1;
}
struct UploadStage{
    const Parent& root;std::string name,path;Fd dir,file;
    explicit UploadStage(const Parent& p):root(p){}
    ~UploadStage(){if(dir.n>=0)unlinkat(dir.n,"archive.spc",0);if(!name.empty())unlinkat(root.dir.n,name.c_str(),AT_REMOVEDIR);}
    bool prepare(const std::string& original,int inputFd,std::uint64_t bytes,const std::string& expected,const Key& key,const std::function<bool()>& stop){
        std::array<unsigned char,16> id{};if(RAND_bytes(id.data(),static_cast<int>(id.size()))!=1)return false;
        const auto tmp=".syspulse-cloud-"+hex(id.data(),id.size());if(mkdirat(root.dir.n,tmp.c_str(),0700))return false;name=tmp;dir=Fd(openat(root.dir.n,name.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));if(dir.n<0||!privateDir(dir.n))return false;
        file=Fd(openat(dir.n,"archive.spc",O_RDWR|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600));if(file.n<0||lseek(inputFd,0,SEEK_SET)<0)return false;
        std::array<unsigned char,65536>b{};auto left=bytes;while(left){if(stop&&stop())return false;auto n=static_cast<std::size_t>(std::min<std::uint64_t>(left,b.size()));if(!readAll(inputFd,b.data(),n)||!writeAll(file.n,b.data(),n))return false;left-=n;}
        Hash h{};if(!atEnd(inputFd)||digestFile(file.n,bytes)!=expected||!crypt(file.n,-1,key,bytes,false,h,stop)||fchmod(file.n,0400)||fsync(file.n))return false;
        path=original.substr(0,original.find_last_of('/')+1)+name+"/archive.spc";return true;
    }
    bool unchanged(std::uint64_t bytes,const std::string& expected){struct stat a{},b{};return file.n>=0&&!fstat(file.n,&a)&&!fstatat(dir.n,"archive.spc",&b,AT_SYMLINK_NOFOLLOW)&&same(a,b)&&digestFile(file.n,bytes)==expected;}
};
}
#endif
#include "cloud_delta.inc"
bool cloudRemoteListing(std::string_view data,std::string_view alias){
#if defined(__linux__)
    return providerListingImpl(data,alias);
#else
    (void)data;(void)alias;return false;
#endif
}
bool cloudRemoteProvider(std::string_view data,std::string_view alias){
#if defined(__linux__)
    auto j=parseJson(data);if(!j||!json_object_is_type(j.get(),json_type_array)||json_object_array_length(j.get())>128)return false;unsigned found=0;for(std::size_t i=0;i<json_object_array_length(j.get());++i){auto* item=json_object_array_get_idx(j.get(),i);if(!json_object_is_type(item,json_type_object))return false;auto name=field(item,"name");if(name==alias||name==std::string(alias)+":"){auto type=field(item,"type");if(field(item,"source")!="file"||(type!="drive"&&type!="dropbox"&&type!="pcloud"&&type!="onedrive"&&type!="box"))return false;++found;}}return found==1;
#else
    (void)data;(void)alias;return false;
#endif
}
int runCloudAccountCheck(const std::string& config,const std::string& remote,std::istream& in,std::ostream& out,const std::function<bool()>& cancelled){
    if(config=="auto")return runCloudAccountCheck(managedCloudConfig(remote),remote,in,out,cancelled);
#if defined(__linux__)
    if(!ordinary()||!validCloudRemote(remote)||!cloudAdapterAvailable()||!trusted("/usr/bin/secret-tool")||!configPrivate(config)){out<<"Account check requires a qualified managed adapter or distro rclone, Secret Service, private encrypted configuration and named folder.\n";return 4;}
    const auto alias=remote.substr(0,remote.find(':'));out<<"Check the explicitly configured account type and current free quota; provider may refresh authorization. No backup is uploaded. Type CHECK ACCOUNT\n"<<std::flush;std::string answer;if(!std::getline(in,answer)||answer!="CHECK ACCOUNT"||(cancelled&&cancelled()))return 2;
    const std::vector<std::string> base{"--config",config,"--ask-password=false","--password-command","/usr/bin/secret-tool lookup application syspulse-cloud profile "+alias,"--retries","1","--low-level-retries","2","--contimeout","15s","--timeout","60s","--transfers","1","--checkers","1"};
    std::string data;auto collect=[&](const unsigned char* p,std::size_t n){if(n>65536-data.size())return false;data.append(reinterpret_cast<const char*>(p),n);return true;};auto call=[&](std::vector<std::string> a){if(!configPrivate(config))return false;a.insert(a.end(),base.begin(),base.end());return rclone(std::move(a),collect,cancelled);};
    if(!call({"listremotes","--long"})||!providerListingImpl(data,alias)){out<<"Encrypted config unlock or approved direct-provider discovery failed.\n";return 4;}
    data.clear();if(!call({"about",alias+":","--json"})){out<<"Provider quota query failed; verify login, keyring and connectivity.\n";return 4;}auto quota=parseJson(data);json_object* free=nullptr;if(!quota||!json_object_object_get_ex(quota.get(),"free",&free)||!json_object_is_type(free,json_type_int)||json_object_get_int64(free)<0){out<<"Provider free quota unavailable; no upload admitted.\n";return 4;}
    out<<"Account preflight passed; current reported free bytes: "<<json_object_get_int64(free)<<". Account identity and restore not yet independently qualified.\n";return 0;
#else
    (void)config;(void)remote;(void)in;(void)out;(void)cancelled;return 4;
#endif
}
static int runCloudTransferPinned(bool upload,const std::string& file,const std::string& key,const std::string& config,const std::string& remote,const std::string& expected,std::istream& in,std::ostream& out,const std::function<bool()>& cancelled,const std::string& pinnedConfig,const std::string& pinnedArchive,const std::string& pinnedKey,const std::string& fixedObject){
#if defined(__linux__)
    auto refuse=[&]{out<<"Cloud transfer not verified. Keep local backup; any remote partial object must be reviewed, never automatically deleted.\n";return 4;};
    if(!ordinary()||!validCloudRemote(remote)||(upload?!expected.empty():!validHash(expected))||!cloudAdapterAvailable()||!trusted("/usr/bin/secret-tool")||!configPrivate(config)){out<<"Requires a qualified managed adapter or distro rclone and secret-tool, a private encrypted configuration and a named destination. No connection attempted.\n";return 4;}
    if(!pinnedConfig.empty()&&configDigest(config)!=pinnedConfig)return refuse();
    auto kp=parent(key),fp=parent(file);if(!kp||!fp||!privateDir(kp->dir.n)||!privateDir(fp->dir.n))return refuse();struct stat ks{},ss{};Key secret;auto kf=input(*kp,ks,32);if(kf.n<0||(ks.st_mode&0777)!=0600||ks.st_size!=32||!readAll(kf.n,secret.bytes.data(),32)||!atEnd(kf.n))return refuse();
    if(!pinnedKey.empty()&&digestFile(kf.n,32)!=pinnedKey)return refuse();
    const auto alias=remote.substr(0,remote.find(':'));std::string object=remote,hash;Fd source;std::uint64_t bytes=0;Hash verified{};
    if(upload){source=input(*fp,ss,cap+44);if(source.n<0||(ss.st_mode&0777)!=0600||ss.st_size<44||(ks.st_dev==ss.st_dev&&ks.st_ino==ss.st_ino)||!crypt(source.n,-1,secret,static_cast<std::uint64_t>(ss.st_size),false,verified,cancelled)||!stable(source.n,*fp,ss))return refuse();bytes=static_cast<std::uint64_t>(ss.st_size);hash=digestFile(source.n,bytes);std::array<unsigned char,16> id{};if(hash.empty()||RAND_bytes(id.data(),static_cast<int>(id.size()))!=1)return refuse();if(!pinnedArchive.empty()&&hash!=pinnedArchive)return refuse();
        if(!fixedObject.empty()){if(fixedObject.size()!=39||fixedObject.rfind("sp-",0)!=0||fixedObject.substr(35)!=".spc"||!validHash(fixedObject.substr(3,32)+fixedObject.substr(3,32)))return refuse();object+="/"+fixedObject;}else object+="/sp-"+hex(id.data(),id.size())+".spc";
        if(!validCloudRemote(object))return refuse();}else if(!absent(*fp))return refuse();
    out<<(upload?"Upload an authenticated encrypted archive to a new object; verify complete remote readback.\n":"Download a specific encrypted object, verify pinned SHA256 and authentication, publish a new local archive.\n")<<"Cloud object: "<<object<<"\nLocal archive: "<<file<<"\nType "<<(upload?"UPLOAD ENCRYPTED":"FETCH ENCRYPTED")<<'\n'<<std::flush;std::string answer;if(!std::getline(in,answer)||answer!=(upload?"UPLOAD ENCRYPTED":"FETCH ENCRYPTED"))return 2;
    const std::vector<std::string> base{"--config",config,"--ask-password=false","--password-command","/usr/bin/secret-tool lookup application syspulse-cloud profile "+alias,"--retries","1","--low-level-retries","2","--contimeout","15s","--timeout","60s","--transfers","1","--checkers","1"};
    auto invoke=[&](std::vector<std::string> a,const Receive& receive){if(!configPrivate(config)||(!pinnedConfig.empty()&&configDigest(config)!=pinnedConfig)||(cancelled&&cancelled()))return false;a.insert(a.end(),base.begin(),base.end());return rclone(std::move(a),receive,cancelled)&&(pinnedConfig.empty()||configDigest(config)==pinnedConfig);};
    std::string data;auto collect=[&](const unsigned char* p,std::size_t n){if(n>65536-data.size())return false;data.append(reinterpret_cast<const char*>(p),n);return true;};
    if(!invoke({"listremotes","--long"},collect)||!providerListingImpl(data,alias))return refuse();
    data.clear();
    if(upload&&!fixedObject.empty()){
        const auto existing=readback(invoke,object,hash,bytes);
        if(existing==Readback::Invalid)return refuse();
        if(existing==Readback::Match){
            if(!stable(source.n,*fp,ss)||!stable(kf.n,*kp,ks)||digestFile(source.n,bytes)!=hash||(cancelled&&cancelled())||(!pinnedConfig.empty()&&configDigest(config)!=pinnedConfig))return refuse();
            out<<"Encrypted transfer readback verified: "<<object<<"\nSHA256: "<<hash<<"\nExisting immutable object verified; no upload needed.\n";return 0;
        }
    }
    if(upload){if(!invoke({"about",alias+":","--json"},collect))return refuse();auto quota=parseJson(data);json_object* free=nullptr;if(!quota||!json_object_object_get_ex(quota.get(),"free",&free)||!json_object_is_type(free,json_type_int)||json_object_get_int64(free)<0||static_cast<std::uint64_t>(json_object_get_int64(free))<bytes)return refuse();if(!stable(source.n,*fp,ss)||!stable(kf.n,*kp,ks)||digestFile(source.n,bytes)!=hash)return refuse();
        // Stage and re-authenticate ciphertext, rather than reopen the user's source for transfer.
        UploadStage staged(*fp);if(!staged.prepare(file,source.n,bytes,hash,secret,cancelled)||!stable(source.n,*fp,ss)||!staged.unchanged(bytes,hash))return refuse();
        if(!invoke({"copyto",staged.path,object,"--immutable"},[](const unsigned char*,std::size_t n){return n==0;})||!staged.unchanged(bytes,hash))return refuse();}
    // Download to anonymous private inode; never expose unverified data at destination.
    auto stagingFile=Fd(openat(fp->dir.n,".",O_TMPFILE|O_RDWR|O_CLOEXEC,0600));if(stagingFile.n<0)return refuse();std::uint64_t received=0;auto store=[&](const unsigned char* p,std::size_t n){if(n>(cap+44)-received||(upload&&n>bytes-received))return false;if(!writeAll(stagingFile.n,p,n))return false;received+=n;return true;};
    if(!invoke({"cat",object},store)||received<44||(upload&&received!=bytes)||!stable(kf.n,*kp,ks))return refuse();
    auto actual=digestFile(stagingFile.n,received);if(actual.empty()||actual!=(upload?hash:expected)||!crypt(stagingFile.n,-1,secret,received,false,verified,cancelled))return refuse();
    if(upload){if(!stable(source.n,*fp,ss)||digestFile(source.n,bytes)!=hash)return refuse();}else if(!publish(*fp,stagingFile.n))return refuse();out<<"Encrypted transfer readback verified: "<<object<<"\nSHA256: "<<actual<<"\nThis is file-level recovery evidence, not a full-system restore.\n";return 0;
#else
    (void)upload;(void)file;(void)key;(void)config;(void)remote;(void)expected;(void)in;(void)cancelled;(void)pinnedConfig;(void)pinnedArchive;(void)pinnedKey;(void)fixedObject;out<<"Unavailable on this OS.\n";return 4;
#endif
}
int runCloudTransfer(bool upload,const std::string& file,const std::string& key,const std::string& config,const std::string& remote,const std::string& expected,std::istream& in,std::ostream& out,const std::function<bool()>& cancelled){return runCloudTransferPinned(upload,file,key,config=="auto"?managedCloudConfig(remote):config,remote,expected,in,out,cancelled,{},{},{},{});}
#if defined(__linux__)
namespace {
struct LocalProfile{std::string source,key,workspace;std::uint64_t hours=0;std::array<std::uint64_t,6> identity{};std::string keyHash{};};
bool decimal(std::string_view s,std::uint64_t& x){if(s.empty()||s.size()>20)return false;x=0;for(char c:s){if(c<'0'||c>'9'||x>(UINT64_MAX-static_cast<unsigned>(c-'0'))/10)return false;x=x*10+static_cast<unsigned>(c-'0');}return true;}
std::string identityText(const LocalProfile& p){std::string s;for(auto x:p.identity)s+=std::to_string(x)+"\n";return s;}
std::string profileText(const LocalProfile& p){return "SPPROFILE1\n"+p.source+"\n"+p.key+"\n"+p.workspace+"\n"+std::to_string(p.hours)+"\n"+identityText(p)+p.keyHash+"\n";}
bool parseProfile(const std::string& s,LocalProfile& p){std::istringstream in(s);std::string line;if(!std::getline(in,line)||line!="SPPROFILE1"||!std::getline(in,p.source)||!std::getline(in,p.key)||!std::getline(in,p.workspace)||!std::getline(in,line)||!decimal(line,p.hours)||p.hours<1||p.hours>168)return false;for(auto& x:p.identity)if(!std::getline(in,line)||!decimal(line,x))return false;return std::getline(in,p.keyHash)&&validHash(p.keyHash)&&in.peek()==std::char_traits<char>::eof()&&profileText(p)==s;}
bool profileIdentity(LocalProfile& p,const Parent& pp,bool enroll){auto s=parent(p.source),k=parent(p.key),w=parent(p.workspace);if(!s||!k||!w||!privateDir(k->dir.n))return false;Fd sf(openat(s->dir.n,s->leaf.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC)),wf(openat(w->dir.n,w->leaf.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));struct stat ss{},ws{},ks{};auto kf=input(*k,ks,32);if(sf.n<0||wf.n<0||kf.n<0||ks.st_size!=32||(ks.st_mode&0777)!=0600||!dirInfo(sf.n,ss)||!privateDir(wf.n)||fstat(wf.n,&ws)||ancestor(k->dir.n,ss)||ancestor(wf.n,ss)||ancestor(pp.dir.n,ss))return false;std::array<std::uint64_t,6> ids{static_cast<std::uint64_t>(ss.st_dev),static_cast<std::uint64_t>(ss.st_ino),static_cast<std::uint64_t>(ks.st_dev),static_cast<std::uint64_t>(ks.st_ino),static_cast<std::uint64_t>(ws.st_dev),static_cast<std::uint64_t>(ws.st_ino)};const auto keyHash=digestFile(kf.n,32);if(!validHash(keyHash)||!stable(kf.n,*k,ks))return false;if(enroll){p.identity=ids;p.keyHash=keyHash;}return ids==p.identity&&keyHash==p.keyHash;}
std::string boundedText(int fd,off_t n){if(n<=0||n>16384)return {};std::string s(static_cast<std::size_t>(n),'\0');if(lseek(fd,0,SEEK_SET)<0||!readAll(fd,reinterpret_cast<unsigned char*>(s.data()),s.size())||!atEnd(fd))return {};return s;}
bool newText(const Parent& p,const std::string& s){auto f=staging(p);return f.n>=0&&writeAll(f.n,reinterpret_cast<const unsigned char*>(s.data()),s.size())&&publish(p,f.n);}
struct LocalReceipt{std::uint64_t epoch=0;std::string object,hash;};
bool parseReceipt(const std::string& s,LocalReceipt& r){std::istringstream in(s);std::string line;if(!std::getline(in,line)||line!="SPRECEIPT1"||!std::getline(in,line)||!decimal(line,r.epoch)||!r.epoch||!std::getline(in,r.object)||!std::getline(in,r.hash)||!validHash(r.hash)||in.peek()!=std::char_traits<char>::eof())return false;return s=="SPRECEIPT1\n"+std::to_string(r.epoch)+"\n"+r.object+"\n"+r.hash+"\n"&&r.object.size()==39&&r.object.rfind("sp-",0)==0&&r.object.substr(35)==".spc"&&std::all_of(r.object.begin()+3,r.object.begin()+35,[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');});}
bool scanLocalReceipts(const Parent& pp,LocalReceipt& latest,const std::function<bool()>& stop,std::vector<LocalReceipt>* all){
    DirStream ds(pp.dir.n);if(!ds.p)return false;
    const auto prefix=pp.leaf+".receipt-";unsigned count=0,scanned=0;
    std::set<std::uint64_t> epochs;std::set<std::string> objects;
    errno=0;
    while(auto* e=readdir(ds.p)){
        if(++scanned>16384||(stop&&stop()))return false;
        std::string name=e->d_name;if(name.rfind(prefix,0)!=0){errno=0;continue;}
        if(++count>4096)return false;
        Parent p{Fd(dup(pp.dir.n)),name};struct stat st{};auto f=input(p,st,16384);LocalReceipt r;
        if(f.n<0||(st.st_mode&0777)!=0600||!parseReceipt(boundedText(f.n,st.st_size),r)||!stable(f.n,p,st))return false;
        if(name!=prefix+r.object.substr(3,32)||!epochs.insert(r.epoch).second||!objects.insert(r.object).second)return false;
        if(r.epoch>latest.epoch)latest=r;
        if(all)all->push_back(r);
        errno=0;
    }
    return errno==0;
}
bool lastReceipt(const Parent& pp,LocalReceipt& latest,const std::function<bool()>& stop){return scanLocalReceipts(pp,latest,stop,nullptr);}
// The marker is deliberately separate from the immutable profile. All state
// changes and scheduled runs serialize on the same profile inode.
int pauseState(const Parent& pp,const std::string& hash){
    Parent marker{Fd(dup(pp.dir.n)),pp.leaf+".paused"};
    if(absent(marker))return 0;
    struct stat st{};auto fd=input(marker,st,256);
    if(fd.n<0||(st.st_mode&0777)!=0600||boundedText(fd.n,st.st_size)!="SPPAUSED1\n"+hash+"\n"||!stable(fd.n,marker,st))return -1;
    return 1;
}
bool openProfile(const std::string& path,std::unique_ptr<Parent>& pp,Fd& lock,struct stat& st,LocalProfile& p,std::string& hash){
    pp=parent(path);if(!ordinary()||!pp||!privateDir(pp->dir.n)||!treePart(pp->leaf)||pp->leaf.size()>64)return false;
    lock=input(*pp,st,16384);if(lock.n<0||(st.st_mode&0777)!=0600||flock(lock.n,LOCK_EX|LOCK_NB)||!parseProfile(boundedText(lock.n,st.st_size),p))return false;
    hash=digestFile(lock.n,static_cast<std::uint64_t>(st.st_size));return validHash(hash)&&stable(lock.n,*pp,st);
}
// No shell, percent specifiers, environment substitution or ambiguous quoting
// may enter the generated systemd ExecStart line.
bool timerPath(std::string_view path){return !path.empty()&&path.front()=='/'&&std::all_of(path.begin(),path.end(),[](char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='/'||c=='_'||c=='-'||c=='.'||c==' ';});}
bool verifiedLocalReceipt(const LocalProfile& p,const LocalReceipt& r,const std::function<bool()>& stop,std::string* bundleDigest=nullptr){
    auto a=parent(p.workspace+"/"+r.object),k=parent(p.key);
    if(!a||!k||!privateDir(a->dir.n)||!privateDir(k->dir.n)||(stop&&stop()))return false;
    struct stat st{},ks{},ws{};auto fd=input(*a,st,treeCipherCap+44),kf=input(*k,ks,32);
    if(fd.n<0||kf.n<0||(st.st_mode&0777)!=0600||(ks.st_mode&0777)!=0600||ks.st_size!=32||fstat(a->dir.n,&ws))return false;
    if(static_cast<std::uint64_t>(ks.st_dev)!=p.identity[2]||static_cast<std::uint64_t>(ks.st_ino)!=p.identity[3]||static_cast<std::uint64_t>(ws.st_dev)!=p.identity[4]||static_cast<std::uint64_t>(ws.st_ino)!=p.identity[5])return false;
    if(digestFile(kf.n,32)!=p.keyHash||lseek(kf.n,0,SEEK_SET)<0||digestFile(fd.n,static_cast<std::uint64_t>(st.st_size),stop)!=r.hash)return false;
    Key key;if(!readAll(kf.n,key.bytes.data(),32)||!atEnd(kf.n))return false;
    Fd bundle(openat(a->dir.n,".",O_TMPFILE|O_RDWR|O_CLOEXEC,0600));Hash digest{};
    if(bundle.n<0||!crypt(fd.n,bundle.n,key,static_cast<std::uint64_t>(st.st_size),false,digest,stop))return false;
    TreeState t{bundle.n,st.st_dev,0,0,{},stop,ks,{}};
    if(!unpackTree(t,-1)||!stable(fd.n,*a,st)||!stable(kf.n,*k,ks)||(stop&&stop()))return false;
    if(bundleDigest)*bundleDigest=hex(digest.data(),digest.size());
    return true;
}
}
#endif
int createCloudLocalProfile(const std::string& path,const std::string& source,const std::string& key,const std::string& workspace,const std::string& hours,std::istream& in,std::ostream& out){
#if defined(__linux__)
    LocalProfile p{source,key,workspace,0,{},{}};auto pp=parent(path);if(!ordinary()||!pp||!privateDir(pp->dir.n)||!treePart(pp->leaf)||pp->leaf.size()>64||!absent(*pp)||!decimal(hours,p.hours)||p.hours<1||p.hours>168||!profileIdentity(p,*pp,true))return 4;
    out<<"Authorize recurring LOCAL encrypted directory backups only (no cloud upload). Source: "<<source<<"\nDestination: "<<workspace<<"\nInterval hours: "<<p.hours<<"\nType ENABLE LOCAL BACKUP\n"<<std::flush;std::string yes;if(!std::getline(in,yes)||yes!="ENABLE LOCAL BACKUP")return 2;if(!profileIdentity(p,*pp,false)||!newText(*pp,profileText(p)))return 4;out<<"Local backup profile saved; invoke the due-check runner from an explicitly configured user timer. No timer installed.\n";return 0;
#else
    (void)path;(void)source;(void)key;(void)workspace;(void)hours;(void)in;(void)out;return 4;
#endif
}
int runCloudLocalProfile(const std::string& path,std::ostream& out,const std::function<bool()>& stop,const std::string& expectedProfile){
#if defined(__linux__)
    auto refuse=[&]{out<<"Local profile not completed; preserve prior archives, pending transaction and receipts.\n";return 4;};
    std::unique_ptr<Parent> pp;Fd lock;struct stat st{};LocalProfile p;std::string profileHash;
    if(!openProfile(path,pp,lock,st,p,profileHash)||(!expectedProfile.empty()&&expectedProfile!=profileHash))return refuse();
    const int paused=pauseState(*pp,profileHash);if(paused<0||(stop&&stop()))return refuse();if(paused){out<<"Paused: no backup or network operation performed.\n";return 0;}
    LocalReceipt last;if(!lastReceipt(*pp,last,stop))return refuse();const auto now=std::time(nullptr);if(now<=0||last.epoch>static_cast<std::uint64_t>(now))return refuse();
    std::string previousBundleDigest;
    if(last.epoch&&!verifiedLocalReceipt(p,last,stop,&previousBundleDigest))return refuse();
    Parent pending{Fd(dup(pp->dir.n)),pp->leaf+".pending"};
    std::string id,marker;std::uint64_t started=0;struct stat ps{};Fd pf;
    auto markerText=[&]{return "SPPENDING1\n"+profileHash+"\n"+std::to_string(started)+"\n"+id+"\n";};
    auto readPending=[&]{
        pf=input(pending,ps,256);if(pf.n<0||(ps.st_mode&0777)!=0600)return false;
        marker=boundedText(pf.n,ps.st_size);std::istringstream stream(marker);std::string line,hash;
        if(!std::getline(stream,line)||line!="SPPENDING1"||!std::getline(stream,hash)||hash!=profileHash||!std::getline(stream,line)||!decimal(line,started)||!started||started>static_cast<std::uint64_t>(now)||!std::getline(stream,id)||id.size()!=32||!validHash(id+id))return false;
        return marker==markerText()&&stable(pf.n,pending,ps);
    };
    auto markerStable=[&]{return stable(pf.n,pending,ps)&&stable(lock.n,*pp,st)&&!(stop&&stop());};
    auto clearPending=[&]{return markerStable()&&!unlinkat(pending.dir.n,pending.leaf.c_str(),0)&&!fsync(pending.dir.n);};
    if(!absent(pending)){
        if(!readPending())return refuse();
        if(last.epoch&&last.object=="sp-"+id+".spc"){
            if(last.epoch<started||!clearPending())return refuse();
            out<<"Recovered completed transaction; existing archive and receipt verified. No duplicate created.\n";return 0;
        }
        if(last.epoch&&(started<last.epoch||started-last.epoch<p.hours*3600))return refuse();
    }else{
        if(!profileIdentity(p,*pp,false)||!stable(lock.n,*pp,st)||(stop&&stop()))return refuse();
        if(last.epoch&&static_cast<std::uint64_t>(now)-last.epoch<p.hours*3600){out<<"Not due: last local backup independently authenticated.\n";return 0;}
        std::array<unsigned char,16>b{};if(RAND_bytes(b.data(),b.size())!=1)return refuse();id=hex(b.data(),b.size());started=static_cast<std::uint64_t>(now);
        if(!newText(pending,markerText())||!readPending())return refuse();
    }
    const auto object="sp-"+id+".spc",archive=p.workspace+"/"+object;auto ap=parent(archive);if(!ap||!privateDir(ap->dir.n)||!markerStable())return refuse();
    // A crash after publication must reuse the same object, never replace it.
    if(absent(*ap)){
        if(!profileIdentity(p,*pp,false))return refuse();
        std::istringstream yes("SEAL TREE\n");std::ostringstream hidden;
        const auto result=runCloudTreePinned(true,p.source,p.key,archive,yes,hidden,stop,{},p.keyHash,previousBundleDigest);
        if(!profileIdentity(p,*pp,false))return refuse();
        if(result==10){
            std::string rechecked;
            if(!last.epoch||!absent(*ap)||!verifiedLocalReceipt(p,last,stop,&rechecked)||rechecked!=previousBundleDigest||!clearPending())return refuse();
            out<<"Unchanged directory content: authenticated previous snapshot retained; no duplicate archive or receipt created. Next due invocation rechecks content.\n";return 0;
        }
        if(result!=0)return refuse();
    }
    struct stat as{};auto af=input(*ap,as,treeCipherCap+44);if(af.n<0)return refuse();
    const auto hash=digestFile(af.n,static_cast<std::uint64_t>(as.st_size));const auto finished=std::time(nullptr);
    LocalReceipt receipt{static_cast<std::uint64_t>(finished),object,hash};
    if(finished<now||receipt.epoch<=last.epoch||!validHash(hash)||!stable(af.n,*ap,as)||!verifiedLocalReceipt(p,receipt,stop))return refuse();
    Parent rp{Fd(dup(pp->dir.n)),pp->leaf+".receipt-"+id};
    if(!markerStable()||!newText(rp,"SPRECEIPT1\n"+std::to_string(receipt.epoch)+"\n"+object+"\n"+hash+"\n")||!clearPending())return refuse();
    out<<"Scheduled local archive authenticated and append-only receipt recorded. No network used.\n";return 0;
#else
    (void)path;(void)out;(void)stop;(void)expectedProfile;return 4;
#endif
}

int setCloudLocalPause(const std::string& path,bool pause,std::istream& in,std::ostream& out){
#if defined(__linux__)
    std::unique_ptr<Parent> pp;Fd lock;struct stat st{};LocalProfile p;std::string hash;
    if(!openProfile(path,pp,lock,st,p,hash))return 4;
    const auto state=pauseState(*pp,hash);if(state<0)return 4;
    out<<"Type "<<(pause?"PAUSE LOCAL BACKUP":"RESUME LOCAL BACKUP")<<"\n"<<std::flush;std::string answer;
    if(!std::getline(in,answer)||answer!=(pause?"PAUSE LOCAL BACKUP":"RESUME LOCAL BACKUP"))return 2;
    if(!stable(lock.n,*pp,st)||(!pause&&!profileIdentity(p,*pp,false)))return 4;
    if(state==static_cast<int>(pause)){out<<"Profile already in requested state.\n";return 0;}
    Parent marker{Fd(dup(pp->dir.n)),pp->leaf+".paused"};
    if(pause){if(!newText(marker,"SPPAUSED1\n"+hash+"\n"))return 4;}
    else if(pauseState(*pp,hash)!=1||unlinkat(pp->dir.n,marker.leaf.c_str(),0)||fsync(pp->dir.n))return 4;
    out<<(pause?"Local backup paused. Existing archives retained.\n":"Local backup resumed; next timer invocation checks due time.\n");return 0;
#else
    (void)path;(void)pause;(void)in;(void)out;return 4;
#endif
}
#if defined(__linux__)
namespace {
struct CloudGrant{std::string profileHash,config,configHash,remote;};
std::string grantText(const CloudGrant& g){return "SPCLOUDGRANT1\n"+g.profileHash+"\n"+g.config+"\n"+g.configHash+"\n"+g.remote+"\n";}
bool parseGrant(const std::string& text,CloudGrant& g){
    std::istringstream in(text);std::string magic;
    return std::getline(in,magic)&&magic=="SPCLOUDGRANT1"&&std::getline(in,g.profileHash)&&validHash(g.profileHash)&&std::getline(in,g.config)&&parent(g.config)&&std::getline(in,g.configHash)&&validHash(g.configHash)&&std::getline(in,g.remote)&&validCloudRemote(g.remote+"/sp-"+std::string(32,'a')+".spc")&&text==grantText(g);
}
bool readGrant(const Parent& pp,const std::string& profileHash,CloudGrant& g){
    Parent gp{Fd(dup(pp.dir.n)),pp.leaf+".cloud"};struct stat st{};auto fd=input(gp,st,16384);
    return fd.n>=0&&(st.st_mode&0777)==0600&&parseGrant(boundedText(fd.n,st.st_size),g)&&g.profileHash==profileHash&&stable(fd.n,gp,st);
}
std::string grantDigest(const CloudGrant& g){auto text=grantText(g);Hash digest{};unsigned n=0;if(EVP_Digest(text.data(),text.size(),digest.data(),&n,EVP_sha256(),nullptr)!=1||n!=digest.size())return {};return hex(digest.data(),digest.size());}
std::string cloudReceiptText(const CloudGrant& g,const LocalReceipt& r){return "SPCLOUDRECEIPT1\n"+g.profileHash+"\n"+g.configHash+"\n"+g.remote+"/"+r.object+"\n"+r.hash+"\n";}
}
#endif
static int exportProfileTimer(const std::string& path,const std::string& dest,std::istream& in,std::ostream& out,bool cloud){
#if defined(__linux__)
    std::unique_ptr<Parent> pp;Fd lock;struct stat st{};LocalProfile p;std::string hash;
    auto target=parent(dest);if(!timerPath(path)||!timerPath(dest)||!target||!privateDir(target->dir.n)||!absent(*target)||!openProfile(path,pp,lock,st,p,hash)||!profileIdentity(p,*pp,false)||pauseState(*pp,hash)<0)return 4;
    auto source=parent(p.source);struct stat ss{};if(!source||fstatat(source->dir.n,source->leaf.c_str(),&ss,AT_SYMLINK_NOFOLLOW)||ancestor(target->dir.n,ss))return 4;
    CloudGrant grant;std::string grantHash;
    if(cloud&&(!readGrant(*pp,hash,grant)||configDigest(grant.config)!=grant.configHash||!validHash(grantHash=grantDigest(grant))))return 4;
    // Hash the profile path, not mutable content, to prevent unit-name collisions
    // when distinct profiles happen to share identical configuration.
    Hash nameHash{};unsigned len=0;if(EVP_Digest(path.data(),path.size(),nameHash.data(),&len,EVP_sha256(),nullptr)!=1||len!=nameHash.size())return 4;
    const auto name=std::string(cloud?"syspulse-cloud-":"syspulse-local-")+hex(nameHash.data(),16);
    const std::string kind=cloud?"cloud":"local";
    const auto cmd=cloud?"--cloud-scheduled-run":"--cloud-local-profile-run";
    const auto service="[Unit]\nDescription=SysPulse "+kind+" encrypted backup due check\n[Service]\nType=oneshot\nExecStart=/usr/bin/syspulse-native-inspect "+cmd+" \""+path+"\" "+hash+(cloud?" "+grantHash:"")+"\nUMask=0077\nNoNewPrivileges=yes\nNice=10\nTimeoutStartSec=60min\n";
    const auto timer="[Unit]\nDescription=SysPulse "+kind+" backup schedule\n[Timer]\nOnCalendar=hourly\nPersistent=true\nAccuracySec=1min\nUnit="+name+".service\n[Install]\nWantedBy=timers.target\n";
    const std::string token=cloud?"EXPORT CLOUD TIMER":"EXPORT LOCAL TIMER";
    out<<"Export an ordinary-user timer for this exact "<<kind<<" profile only; does not install or enable it. Type "<<token<<"\n"<<std::flush;std::string answer;if(!std::getline(in,answer)||answer!=token)return 2;
    CloudGrant current;if(cloud&&(!readGrant(*pp,hash,current)||grantDigest(current)!=grantHash||configDigest(current.config)!=current.configHash))return 4;
    if(!stable(lock.n,*pp,st)||!profileIdentity(p,*pp,false)||mkdirat(target->dir.n,target->leaf.c_str(),0700))return 4;
    Fd dir(openat(target->dir.n,target->leaf.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));if(dir.n<0||!privateDir(dir.n))return 4;
    Parent sp{Fd(dup(dir.n)),name+".service"},tp{Fd(dup(dir.n)),name+".timer"};
    if(!newText(sp,service)||!newText(tp,timer)||fsync(target->dir.n))return 4;
    out<<"Exported timer and service: "<<dest<<"/"<<name<<".{timer,service}\nNot installed or activated. Review and link both files using systemctl --user, then enable the timer explicitly.\n";return 0;
#else
    (void)path;(void)dest;(void)in;(void)out;(void)cloud;return 4;
#endif
}
int exportCloudLocalTimer(const std::string& p,const std::string& d,std::istream& i,std::ostream& o){return exportProfileTimer(p,d,i,o,false);}
int exportCloudScheduleTimer(const std::string& p,const std::string& d,std::istream& i,std::ostream& o){return exportProfileTimer(p,d,i,o,true);}
int restoreCloudLocalProfile(const std::string& path,const std::string& dest,std::istream& in,std::ostream& out,const std::function<bool()>& stop){
#if defined(__linux__)
    std::unique_ptr<Parent> pp;Fd lock;struct stat st{};LocalProfile p;std::string hash;LocalReceipt last;
    // Recovery is deliberately independent of the original source directory.
    if(!openProfile(path,pp,lock,st,p,hash)||!lastReceipt(*pp,last,stop)||!last.epoch||!verifiedLocalReceipt(p,last,stop))return 4;
    out<<"Restore the latest authenticated scheduled backup to a new directory. Type RESTORE LOCAL PROFILE\n"<<std::flush;std::string answer;if(!std::getline(in,answer)||answer!="RESTORE LOCAL PROFILE")return 2;
    if(!stable(lock.n,*pp,st)||!verifiedLocalReceipt(p,last,stop))return 4;
    std::istringstream yes("RESTORE TREE\n");return runCloudTreePinned(false,p.workspace+"/"+last.object,p.key,dest,yes,out,stop,last.hash,p.keyHash);
#else
    (void)path;(void)dest;(void)in;(void)out;(void)stop;return 4;
#endif
}

int enrollCloudSchedule(const std::string& path,const std::string& config,const std::string& remote,std::istream& in,std::ostream& out,const std::function<bool()>& stop){
    if(config=="auto")return enrollCloudSchedule(path,managedCloudConfig(remote),remote,in,out,stop);
#if defined(__linux__)
    std::unique_ptr<Parent> pp;Fd lock;struct stat st{};LocalProfile p;std::string hash;
    if(!openProfile(path,pp,lock,st,p,hash)||!profileIdentity(p,*pp,false)||pauseState(*pp,hash)<0||!validCloudRemote(remote+"/sp-"+std::string(32,'a')+".spc"))return 4;
    Parent gp{Fd(dup(pp->dir.n)),pp->leaf+".cloud"};Parent direct{Fd(dup(pp->dir.n)),pp->leaf+".dropbox"};if(!absent(gp)||!absent(direct))return 4;
    auto configParent=parent(config),source=parent(p.source);struct stat ss{};
    if(!configParent||!source||fstatat(source->dir.n,source->leaf.c_str(),&ss,AT_SYMLINK_NOFOLLOW)||ancestor(configParent->dir.n,ss))return 4;
    const auto fingerprint=configDigest(config);if(!validHash(fingerprint))return 4;
    out<<"Experimental unattended upload of the latest verified local archive to: "<<remote<<"\nEncrypted configuration changes revoke admission, including provider token refresh; re-enrollment may be necessary. No deletion or provider fallback. Type ENABLE CLOUD SCHEDULE\n"<<std::flush;
    std::string answer;if(!std::getline(in,answer)||answer!="ENABLE CLOUD SCHEDULE")return 2;
    std::istringstream yes("CHECK ACCOUNT\n");
    if(runCloudAccountCheck(config,remote,yes,out,stop)!=0||configDigest(config)!=fingerprint||!stable(lock.n,*pp,st)||!profileIdentity(p,*pp,false)||(stop&&stop()))return 4;
    if(!newText(gp,grantText({hash,config,fingerprint,remote})))return 4;
    out<<"Explicit experimental cloud schedule grant saved. No timer installed or upload performed.\n";return 0;
#else
    (void)path;(void)config;(void)remote;(void)in;(void)out;(void)stop;return 4;
#endif
}
int revokeCloudSchedule(const std::string& path,std::istream& in,std::ostream& out){
#if defined(__linux__)
    std::unique_ptr<Parent> pp;Fd lock;struct stat st{};LocalProfile p;std::string hash;
    if(!openProfile(path,pp,lock,st,p,hash))return 4;
    Parent gp{Fd(dup(pp->dir.n)),pp->leaf+".cloud"};if(absent(gp))return 0;
    CloudGrant grant;if(!readGrant(*pp,hash,grant))return 4;
    out<<"Revoke the recurring cloud transfer grant; retain all backups and receipts. Type DISABLE CLOUD SCHEDULE\n"<<std::flush;std::string answer;
    if(!std::getline(in,answer)||answer!="DISABLE CLOUD SCHEDULE")return 2;
    CloudGrant current;if(!stable(lock.n,*pp,st)||!readGrant(*pp,hash,current)||grantText(grant)!=grantText(current)||unlinkat(gp.dir.n,gp.leaf.c_str(),0)||fsync(gp.dir.n))return 4;
    out<<"Cloud schedule grant revoked. No remote deletion.\n";return 0;
#else
    (void)path;(void)in;(void)out;return 4;
#endif
}
int runCloudSchedule(const std::string& path,std::ostream& out,const std::function<bool()>& stop,const std::string& expectedProfile,const std::string& expectedGrant){
#if defined(__linux__)
    auto refuse=[&]{out<<"Cloud schedule not completed; local archives retained. Review possible remote partial object; no deletion.\n";return 4;};
    // Admit grant before any scheduled activity. Local runner and transfer serialize on profile lock.
    std::string pinned;CloudGrant original;
    {std::unique_ptr<Parent> pp;Fd lock;struct stat st{};LocalProfile p;
     if(!openProfile(path,pp,lock,st,p,pinned)||!readGrant(*pp,pinned,original)||configDigest(original.config)!=original.configHash||(!expectedProfile.empty()&&expectedProfile!=pinned)||(!expectedGrant.empty()&&expectedGrant!=grantDigest(original)))return refuse();
     const auto pause=pauseState(*pp,pinned);if(pause<0)return refuse();if(pause){out<<"Paused: no backup or network operation performed.\n";return 0;}}
    if(runCloudLocalProfile(path,out,stop,pinned)!=0)return refuse();
    std::unique_ptr<Parent> pp;Fd lock;struct stat st{};LocalProfile p;std::string hash;CloudGrant grant;
    if(!openProfile(path,pp,lock,st,p,hash)||hash!=pinned||!readGrant(*pp,hash,grant)||grantText(grant)!=grantText(original)||configDigest(grant.config)!=grant.configHash)return refuse();
    const auto pause=pauseState(*pp,hash);if(pause<0||(stop&&stop()))return refuse();if(pause){out<<"Paused: no cloud transfer performed.\n";return 0;}
    LocalReceipt last;if(!lastReceipt(*pp,last,stop)||!last.epoch||!verifiedLocalReceipt(p,last,stop))return refuse();
    Parent receipt{Fd(dup(pp->dir.n)),pp->leaf+".cloud-receipt-"+last.object.substr(3,32)+"-"+grantDigest(grant).substr(0,32)};
    const auto expected=cloudReceiptText(grant,last);
    if(!absent(receipt)){struct stat rs{};auto rf=input(receipt,rs,16384);if(rf.n<0||(rs.st_mode&0777)!=0600||boundedText(rf.n,rs.st_size)!=expected||!stable(rf.n,receipt,rs))return refuse();out<<"Latest archive already has a matching cloud readback receipt; no duplicate upload.\n";return 0;}
    std::istringstream yes("UPLOAD ENCRYPTED\n");std::ostringstream hidden;
    if(runCloudTransferPinned(true,p.workspace+"/"+last.object,p.key,grant.config,grant.remote,{},yes,hidden,stop,grant.configHash,last.hash,p.keyHash,last.object)!=0)return refuse();
    CloudGrant current;if(!stable(lock.n,*pp,st)||!readGrant(*pp,hash,current)||grantText(current)!=grantText(grant)||configDigest(grant.config)!=grant.configHash||!verifiedLocalReceipt(p,last,stop)||!newText(receipt,expected))return refuse();
    out<<"Scheduled encrypted archive upload and independent ciphertext readback recorded. Full provider restore still requires live qualification.\n";return 0;
#else
    (void)path;(void)out;(void)stop;(void)expectedProfile;(void)expectedGrant;return 4;
#endif
}
int verifyCloudSchedule(const std::string& path,std::istream& in,std::ostream& out,const std::function<bool()>& stop){
#if defined(__linux__)
    auto refuse=[&]{out<<"Current remote recovery evidence unavailable; historical receipt retained. No upload or deletion performed.\n";return 4;};
    std::unique_ptr<Parent> pp;Fd lock;struct stat st{};LocalProfile p;std::string hash;CloudGrant grant;LocalReceipt last;
    if(!openProfile(path,pp,lock,st,p,hash)||!readGrant(*pp,hash,grant)||configDigest(grant.config)!=grant.configHash||!lastReceipt(*pp,last,stop)||!last.epoch||!verifiedLocalReceipt(p,last,stop))return refuse();
    Parent receipt{Fd(dup(pp->dir.n)),pp->leaf+".cloud-receipt-"+last.object.substr(3,32)+"-"+grantDigest(grant).substr(0,32)};
    struct stat rs{},as{};auto rf=input(receipt,rs,16384);auto a=parent(p.workspace+"/"+last.object);
    if(!a||rf.n<0||(rs.st_mode&0777)!=0600||boundedText(rf.n,rs.st_size)!=cloudReceiptText(grant,last)||!stable(rf.n,receipt,rs))return refuse();
    auto af=input(*a,as,cap+44);if(af.n<0||as.st_size<44||digestFile(af.n,static_cast<std::uint64_t>(as.st_size))!=last.hash)return refuse();
    out<<"Read back the latest previously uploaded encrypted archive and compare the authenticated local digest. No new backup, upload or deletion. Type VERIFY CLOUD BACKUP\n"<<std::flush;
    std::string answer;if(!std::getline(in,answer)||answer!="VERIFY CLOUD BACKUP"||(stop&&stop()))return 2;
    const auto alias=grant.remote.substr(0,grant.remote.find(':'));
    const std::vector<std::string> base{"--config",grant.config,"--ask-password=false","--password-command","/usr/bin/secret-tool lookup application syspulse-cloud profile "+alias,"--retries","1","--low-level-retries","2","--contimeout","15s","--timeout","60s","--transfers","1","--checkers","1"};
    auto invoke=[&](std::vector<std::string> args,const Receive& recv){if(configDigest(grant.config)!=grant.configHash||(stop&&stop()))return false;args.insert(args.end(),base.begin(),base.end());return rclone(std::move(args),recv,stop)&&configDigest(grant.config)==grant.configHash;};
    std::string listing;auto collect=[&](const unsigned char* data,std::size_t n){if(n>65536-listing.size())return false;listing.append(reinterpret_cast<const char*>(data),n);return true;};
    if(!invoke({"listremotes","--long"},collect)||!providerListingImpl(listing,alias)||readback(invoke,grant.remote+"/"+last.object,last.hash,static_cast<std::uint64_t>(as.st_size))!=Readback::Match||!stable(af.n,*a,as)||!stable(rf.n,receipt,rs)||!stable(lock.n,*pp,st)||!verifiedLocalReceipt(p,last,stop))return refuse();
    CloudGrant current;if(!readGrant(*pp,hash,current)||grantText(current)!=grantText(grant)||configDigest(grant.config)!=grant.configHash||(stop&&stop()))return refuse();
    out<<"Current remote ciphertext matches authenticated local directory archive. SHA256: "<<last.hash<<"\nNo upload or deletion performed.\n";return 0;
#else
    (void)path;(void)in;(void)out;(void)stop;return 4;
#endif
}
std::string cloudBackupReadiness(){return "User-owned cloud backup foundation: local encrypted file and bounded compressed/deduplicated directory snapshots and new-file/tree recovery; distant-chunk archives use SPTREE02, requiring an R136-or-newer recovery engine. Older SPTREE01 archives remain readable. Experimental rclone Google Drive, Dropbox, pCloud, OneDrive and Box transport supports managed browser enrollment and private encrypted configuration; no rclone provider live-qualified. Explicit two-snapshot encrypted delta creation, direct Dropbox delta upload/fetch, and restore available; retains exact base. New R139 recurring Dropbox grants automatically select authenticated one-layer deltas for significant savings, keep full checkpoints and export portable two-object recovery tickets; earlier grants remain full-only. Sync.com and Proton Drive not enabled. No Central Backup Vault dependency. Local due-check profiles support pause/resume, interrupted transaction recovery, authenticated unchanged-snapshot reuse, source-independent restore and profile-pinned user timer export; experimental recurring cloud grant/runner implemented for existing encrypted accounts; explicit current remote readback verification; timer export is not activation; R137 direct Dropbox user-timer execution is live-qualified. Direct Dropbox browser PKCE enrollment, token refresh and manual encrypted transfer passed R125 target-machine testing; R137 user-timer scheduling, delta transfer, multipart recovery, reauthorization and revocation passed live on the target system. R138 managed enrollment remains unqualified against real additional providers; R139 incremental scheduling and credential write/readback are fixture-qualified only. R140 managed rclone adapter uses independently signed upstream releases, local synthetic transport qualification, atomic version activation, retained rollback and an optional daily user timer. Live upstream and additional-provider qualification pending. Production release remains gated.";}
#include "cloud_oauth.inc"
#include "cloud_managed.inc"

}
