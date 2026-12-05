// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/cloud_backup.hpp"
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
#include <sys/file.h>
#if defined(__linux__)
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/crypto.h>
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
#endif
namespace syspulse::native {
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
constexpr std::uint64_t cap=256ULL*1024*1024;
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
    Header h{};if(enc){if(size>cap)return false;std::copy(magic.begin(),magic.end(),h.begin());if(RAND_bytes(h.data()+8,12)!=1)return false;for(int i=27;i>=20;--i){h[static_cast<std::size_t>(i)]=static_cast<unsigned char>(size&255);size>>=8;}size=length(h);if(!writeAll(dst,h.data(),h.size()))return false;}else{if(!readAll(src,h.data(),h.size())||!std::equal(magic.begin(),magic.end(),h.begin()))return false;auto n=length(h);if(n>cap||size!=n+h.size()+16)return false;size=n;}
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
constexpr std::uint64_t treeCap=128ULL*1024*1024;
constexpr std::size_t chunkSize=65536,windowSize=64,entryCap=2048;
constexpr std::array<unsigned char,8> treeMagic{'S','P','T','R','E','E','0','1'};
struct DirStream{DIR* p=nullptr;explicit DirStream(int fd){int d=dup(fd);if(d>=0){p=fdopendir(d);if(!p)close(d);}}~DirStream(){if(p)closedir(p);}};
bool treePart(std::string_view s){return component(s)&&s.front()!='.'&&s.find('/')==s.npos;}
bool number(int fd,std::uint64_t x){std::array<unsigned char,8>b{};for(int i=7;i>=0;--i){b[static_cast<std::size_t>(i)]=x&255;x>>=8;}return writeAll(fd,b.data(),b.size());}
bool number(int fd,std::uint64_t& x,bool){std::array<unsigned char,8>b{};if(!readAll(fd,b.data(),b.size()))return false;x=0;for(auto c:b)x=(x<<8)|c;return true;}
bool dirInfo(int fd,struct stat& s){return !fstat(fd,&s)&&S_ISDIR(s.st_mode)&&s.st_uid==getuid()&&!(s.st_mode&0022);}
bool ancestor(int fd,const struct stat& root){Fd d(dup(fd));for(unsigned i=0;i<128&&d.n>=0;++i){struct stat a{},b{};if(fstat(d.n,&a))return true;if(a.st_dev==root.st_dev&&a.st_ino==root.st_ino)return true;Fd next(openat(d.n,"..",O_DIRECTORY|O_RDONLY|O_NOFOLLOW|O_CLOEXEC));if(next.n<0||fstat(next.n,&b))return true;if(a.st_dev==b.st_dev&&a.st_ino==b.st_ino)return false;d=std::move(next);}return true;}
struct Window{std::vector<std::vector<unsigned char>> slots;std::size_t pos=0;~Window(){for(auto& s:slots)OPENSSL_cleanse(s.data(),s.size());}void add(const std::vector<unsigned char>& s){if(slots.size()<windowSize)slots.push_back(s);else{OPENSSL_cleanse(slots[pos].data(),slots[pos].size());slots[pos]=s;}pos=(pos+1)%windowSize;}};
struct TreeState{int bundle;dev_t dev;std::uint64_t total=0;std::size_t entries=0;Window window;const std::function<bool()>& stop;struct stat key{};std::vector<std::pair<std::string,struct stat>> inventory{};bool stopped()const{return stop&&stop();}};
bool writeChunk(TreeState& t,const std::vector<unsigned char>& b){for(std::size_t i=0;i<t.window.slots.size();++i)if(t.window.slots[i]==b){unsigned char kind=2;return writeAll(t.bundle,&kind,1)&&number(t.bundle,i);}std::vector<unsigned char> z(compressBound(static_cast<uLong>(b.size())));uLongf n=z.size();if(compress2(z.data(),&n,b.data(),static_cast<uLong>(b.size()),Z_BEST_SPEED)!=Z_OK)return false;const bool compressed=n<b.size();unsigned char kind=compressed?1:0;const bool ok=writeAll(t.bundle,&kind,1)&&number(t.bundle,compressed?n:b.size())&&writeAll(t.bundle,compressed?z.data():b.data(),compressed?n:b.size());OPENSSL_cleanse(z.data(),z.size());if(ok)t.window.add(b);return ok;}
bool packTree(TreeState& t,int fd,const std::string& prefix,unsigned depth){struct stat before{},after{};if(depth>32||!dirInfo(fd,before)||before.st_dev!=t.dev||t.stopped())return false;DirStream ds(fd);if(!ds.p)return false;std::vector<std::string> names;errno=0;while(auto* e=readdir(ds.p)){std::string n=e->d_name;if(n=="."||n=="..")continue;if(!treePart(n)||names.size()>=entryCap)return false;names.push_back(n);errno=0;}if(errno)return false;std::sort(names.begin(),names.end());for(const auto& n:names){if(t.stopped()||++t.entries>entryCap)return false;const auto path=prefix.empty()?n:prefix+"/"+n;if(path.size()>2048)return false;struct stat st{},live{};if(fstatat(fd,n.c_str(),&st,AT_SYMLINK_NOFOLLOW)||st.st_uid!=getuid()||st.st_dev!=t.dev||(st.st_mode&0022)||(st.st_dev==t.key.st_dev&&st.st_ino==t.key.st_ino)||(!S_ISDIR(st.st_mode)&&!S_ISREG(st.st_mode)))return false;const bool isDir=S_ISDIR(st.st_mode);if(!isDir&&(st.st_nlink!=1||st.st_size<0||static_cast<std::uint64_t>(st.st_size)>treeCap-t.total))return false;Fd child(openat(fd,n.c_str(),O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC|(isDir?O_DIRECTORY:0)));if(child.n<0||fstat(child.n,&live)||!same(live,st))return false;t.inventory.emplace_back(path,st);unsigned char kind=isDir?1:2;if(!writeAll(t.bundle,&kind,1)||!number(t.bundle,path.size())||!writeAll(t.bundle,reinterpret_cast<const unsigned char*>(path.data()),path.size()))return false;if(isDir){if(!packTree(t,child.n,path,depth+1))return false;}else{auto left=static_cast<std::uint64_t>(st.st_size);t.total+=left;if(!number(t.bundle,left))return false;while(left){if(t.stopped())return false;std::vector<unsigned char> b(static_cast<std::size_t>(std::min<std::uint64_t>(left,chunkSize)));const bool ok=readAll(child.n,b.data(),b.size())&&writeChunk(t,b);left-=b.size();OPENSSL_cleanse(b.data(),b.size());if(!ok)return false;}if(!atEnd(child.n))return false;}if(fstat(child.n,&live)||fstatat(fd,n.c_str(),&after,AT_SYMLINK_NOFOLLOW)||!same(live,st)||!same(live,after))return false;}
return !fstat(fd,&after)&&same(before,after);}
// Resolve only a child path relative to the new, private restore root.
std::unique_ptr<Parent> treeParent(int root,std::string_view s,bool privateOnly=true){Fd d(dup(root));if(d.n<0||s.empty()||s.size()>2048)return {};for(unsigned i=0;i<33;++i){auto slash=s.find('/');auto part=s.substr(0,slash);if(!treePart(part))return {};std::string p(part);if(slash==s.npos)return std::make_unique<Parent>(Parent{std::move(d),p});Fd next(openat(d.n,p.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));struct stat st{};if(next.n<0||(privateOnly?!privateDir(next.n):!dirInfo(next.n,st)))return {};d=std::move(next);s.remove_prefix(slash+1);}return {};}
bool unchangedTree(TreeState& t,int root){for(const auto& e:t.inventory){if(t.stopped())return false;auto p=treeParent(root,e.first,false);struct stat now{};if(!p||fstatat(p->dir.n,p->leaf.c_str(),&now,AT_SYMLINK_NOFOLLOW)||!same(now,e.second))return false;}return true;}
bool readChunk(TreeState& t,std::size_t size,std::vector<unsigned char>& b){unsigned char kind=0;std::uint64_t n=0;if(!readAll(t.bundle,&kind,1)||!number(t.bundle,n,true))return false;if(kind==2){if(n>=t.window.slots.size()||t.window.slots[n].size()!=size)return false;b=t.window.slots[n];return true;}if(n==0||n>chunkSize||kind>1)return false;b.resize(size);if(kind==0){if(n!=size||!readAll(t.bundle,b.data(),size))return false;}else{if(n>=size)return false;std::vector<unsigned char> z(static_cast<std::size_t>(n));if(!readAll(t.bundle,z.data(),z.size()))return false;uLongf len=size;uLong consumed=static_cast<uLong>(n);auto rc=uncompress2(b.data(),&len,z.data(),&consumed);OPENSSL_cleanse(z.data(),z.size());if(rc!=Z_OK||len!=size||consumed!=n)return false;}t.window.add(b);return true;}
bool unpackTree(TreeState& t,int root){if(lseek(t.bundle,0,SEEK_SET)<0)return false;std::array<unsigned char,8> h{};if(!readAll(t.bundle,h.data(),h.size())||h!=treeMagic)return false;for(;;){unsigned char kind=0;if(t.stopped()||!readAll(t.bundle,&kind,1))return false;if(kind==0)return atEnd(t.bundle)&&!fsync(root);if((kind!=1&&kind!=2)||++t.entries>entryCap)return false;std::uint64_t n=0;if(!number(t.bundle,n,true)||n==0||n>2048)return false;std::string path(static_cast<std::size_t>(n),'\0');if(!readAll(t.bundle,reinterpret_cast<unsigned char*>(path.data()),path.size()))return false;auto p=treeParent(root,path);if(!p||!absent(*p))return false;if(kind==1){if(mkdirat(p->dir.n,p->leaf.c_str(),0700)||fsync(p->dir.n))return false;continue;}if(!number(t.bundle,n,true)||n>treeCap-t.total)return false;t.total+=n;Fd f(openat(p->dir.n,p->leaf.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600));if(f.n<0)return false;while(n){if(t.stopped())return false;auto size=static_cast<std::size_t>(std::min<std::uint64_t>(n,chunkSize));std::vector<unsigned char>b;bool ok=readChunk(t,size,b)&&writeAll(f.n,b.data(),b.size());OPENSSL_cleanse(b.data(),b.size());if(!ok)return false;n-=size;}if(fsync(f.n)||fsync(p->dir.n))return false;}}
// Only a newly created private staging tree is cleaned up, by descriptor, never a user path.
void clearTree(int fd,unsigned depth){if(depth>33)return;DirStream ds(fd);if(!ds.p)return;while(auto* e=readdir(ds.p)){std::string n=e->d_name;if(n=="."||n=="..")continue;Fd child(openat(fd,n.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));if(child.n>=0){clearTree(child.n,depth+1);unlinkat(fd,n.c_str(),AT_REMOVEDIR);}else unlinkat(fd,n.c_str(),0);}}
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
    auto sp=parent(source);if(!sp)return refuse();const bool seal=action==CloudBackupAction::Seal;auto sf=input(*sp,ss,cap+(seal?0:44));if(sf.n<0||(ks.st_dev==ss.st_dev&&ks.st_ino==ss.st_ino))return refuse();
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


int runCloudTree(bool seal,const std::string& source,const std::string& key,const std::string& dest,std::istream& in,std::ostream& out,const std::function<bool()>& cancelled){
#if defined(__linux__)
    auto refuse=[&]{out<<"Directory backup refused or not verified; no successful publication claimed.\n";return 4;};
    if(!ordinary()||(cancelled&&cancelled()))return refuse();
    auto kp=parent(key),sp=parent(source),dp=parent(dest);if(!kp||!sp||!dp||!privateDir(kp->dir.n)||!privateDir(dp->dir.n)||!absent(*dp))return refuse();
    struct stat ks{},ss{};Key secret;auto kf=input(*kp,ks,32);if(kf.n<0||(ks.st_mode&0777)!=0600||ks.st_size!=32||!readAll(kf.n,secret.bytes.data(),32)||!atEnd(kf.n)||!stable(kf.n,*kp,ks))return refuse();
    Fd src=seal?Fd(openat(sp->dir.n,sp->leaf.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC)):input(*sp,ss,cap+44);
    if(src.n<0)return refuse();
    if(seal){if(!dirInfo(src.n,ss)||ancestor(kp->dir.n,ss)||ancestor(dp->dir.n,ss))return refuse();}else if(ks.st_ino==ss.st_ino&&ks.st_dev==ss.st_dev)return refuse();
    out<<(seal?"Encrypt selected directory tree (non-hidden regular files only; hidden, unsafe, special or changing entries refuse the whole backup). Type SEAL TREE\n":"Restore authenticated directory archive to a NEW private directory; no overwrite. Type RESTORE TREE\n")<<std::flush;
    std::string answer;if(!std::getline(in,answer)||answer!=(seal?"SEAL TREE":"RESTORE TREE")||(cancelled&&cancelled()))return 2;
    Fd bundle(openat(dp->dir.n,".",O_TMPFILE|O_RDWR|O_CLOEXEC,0600));if(bundle.n<0)return refuse();Hash digest{},check{};
    TreeState t{bundle.n,ss.st_dev,0,0,{},cancelled,ks,{}};
    if(seal){unsigned char end=0;if(!writeAll(bundle.n,treeMagic.data(),treeMagic.size())||!packTree(t,src.n,"",0)||!writeAll(bundle.n,&end,1))return refuse();struct stat bs{};if(fstat(bundle.n,&bs)||bs.st_size<0||static_cast<std::uint64_t>(bs.st_size)>cap)return refuse();auto enc=staging(*dp);if(enc.n<0||!crypt(bundle.n,enc.n,secret,static_cast<std::uint64_t>(bs.st_size),true,digest,cancelled)||!crypt(enc.n,-1,secret,static_cast<std::uint64_t>(bs.st_size)+44,false,check,cancelled)||CRYPTO_memcmp(digest.data(),check.data(),digest.size())||!unchangedTree(t,src.n)||!stable(src.n,*sp,ss)||!stable(kf.n,*kp,ks)||(cancelled&&cancelled())||!publish(*dp,enc.n))return refuse();}
    else{if(!crypt(src.n,bundle.n,secret,static_cast<std::uint64_t>(ss.st_size),false,digest,cancelled)||!stable(src.n,*sp,ss)||!stable(kf.n,*kp,ks))return refuse();TreeStage stage(*dp);if(!stage.make()||!unpackTree(t,stage.fd.n)||!stable(src.n,*sp,ss)||!stable(kf.n,*kp,ks)||(cancelled&&cancelled())||!stage.publishTree())return refuse();}
    out<<"Verified directory "<<(seal?"archive":"restoration")<<": "<<t.entries<<" entries, "<<t.total<<" logical bytes. Metadata reset to private permissions; no network used.\n";return 0;
#else
    (void)seal;(void)source;(void)key;(void)dest;(void)in;(void)cancelled;out<<"Unavailable on this OS.\n";return 4;
#endif
}

#if defined(__linux__)
namespace {
using Json=std::unique_ptr<json_object,decltype(&json_object_put)>;
Json parseJson(std::string_view s){Json empty(nullptr,json_object_put);if(s.empty()||s.size()>65536)return empty;auto* tok=json_tokener_new_ex(12);if(!tok)return empty;json_tokener_set_flags(tok,JSON_TOKENER_STRICT);auto* v=json_tokener_parse_ex(tok,s.data(),static_cast<int>(s.size()));auto end=json_tokener_get_parse_end(tok);auto err=json_tokener_get_error(tok);json_tokener_free(tok);if(err!=json_tokener_success||end!=s.size()){if(v)json_object_put(v);return empty;}return Json(v,json_object_put);}
std::string field(json_object* obj,const char* name){json_object* v=nullptr;if(!obj||!json_object_object_get_ex(obj,name,&v)||!json_object_is_type(v,json_type_string))return {};return std::string(json_object_get_string(v),static_cast<std::size_t>(json_object_get_string_len(v)));}
bool trusted(const char* path){struct stat st{};return !lstat(path,&st)&&S_ISREG(st.st_mode)&&st.st_uid==0&&!(st.st_mode&0022)&&(st.st_mode&0111);}
using Receive=std::function<bool(const unsigned char*,std::size_t)>;
// Child receives no inherited RCLONE_* variables, proxy settings, or credentials. stdout is bounded by caller; stderr never exported.
bool rclone(std::vector<std::string> args,const Receive& receive,const std::function<bool()>& stop){
    if(!trusted("/usr/bin/rclone")||!trusted("/usr/bin/secret-tool")||(stop&&stop()))return false;
    std::vector<char*> argv{const_cast<char*>("/usr/bin/rclone")};for(auto& x:args)argv.push_back(x.data());argv.push_back(nullptr);
    std::vector<std::string> vars{"PATH=/usr/bin:/bin","LC_ALL=C"};for(const char* n:{"HOME","XDG_RUNTIME_DIR","DBUS_SESSION_BUS_ADDRESS"})if(auto* v=std::getenv(n))vars.emplace_back(std::string(n)+"="+v);
    std::vector<char*> env;for(auto& v:vars)env.push_back(v.data());env.push_back(nullptr);
    int pipes[2];if(pipe2(pipes,O_CLOEXEC))return false;Fd rd(pipes[0]),wr(pipes[1]);if(rd.n<3||wr.n<3)return false;auto flags=fcntl(rd.n,F_GETFL);if(flags<0||fcntl(rd.n,F_SETFL,flags|O_NONBLOCK))return false;
    posix_spawn_file_actions_t fa;posix_spawnattr_t attr;if(posix_spawn_file_actions_init(&fa))return false;if(posix_spawnattr_init(&attr)){posix_spawn_file_actions_destroy(&fa);return false;}
    int rc=posix_spawn_file_actions_addopen(&fa,0,"/dev/null",O_RDONLY,0);if(!rc)rc=posix_spawn_file_actions_adddup2(&fa,wr.n,1);if(!rc)rc=posix_spawn_file_actions_addopen(&fa,2,"/dev/null",O_WRONLY,0);if(!rc)rc=posix_spawn_file_actions_addclosefrom_np(&fa,3);if(!rc)rc=posix_spawnattr_setflags(&attr,POSIX_SPAWN_SETPGROUP);if(!rc)rc=posix_spawnattr_setpgroup(&attr,0);
    pid_t pid=-1;if(!rc)rc=posix_spawn(&pid,"/usr/bin/rclone",&fa,&attr,argv.data(),env.data());posix_spawn_file_actions_destroy(&fa);posix_spawnattr_destroy(&attr);wr=Fd{};if(rc)return false;
    bool ok=true,eof=false,exited=false;int status=0;auto deadline=std::chrono::steady_clock::now()+std::chrono::minutes(15);std::array<unsigned char,65536> b{};
    while(!exited||!eof){if((stop&&stop())||std::chrono::steady_clock::now()>=deadline){ok=false;break;}if(!eof){pollfd p{rd.n,POLLIN|POLLHUP,0};int r=poll(&p,1,100);if(r<0&&errno!=EINTR){ok=false;break;}if(r>0){auto n=read(rd.n,b.data(),b.size());if(n==0)eof=true;else if(n>0){if(!receive(b.data(),static_cast<std::size_t>(n))){ok=false;break;}}else if(errno!=EINTR&&errno!=EAGAIN){ok=false;break;}}}else std::this_thread::sleep_for(std::chrono::milliseconds(20));if(!exited){auto w=waitpid(pid,&status,WNOHANG);if(w==pid)exited=true;else if(w<0&&errno!=EINTR){ok=false;break;}}}
    if(!ok){kill(-pid,SIGKILL);if(!exited)while(waitpid(pid,&status,0)<0&&errno==EINTR){}return false;}return exited&&WIFEXITED(status)&&WEXITSTATUS(status)==0;
}
std::string hex(const unsigned char* p,std::size_t n){const char* d="0123456789abcdef";std::string s;for(std::size_t i=0;i<n;++i){s+=d[p[i]>>4];s+=d[p[i]&15];}return s;}
bool validHash(std::string_view s){return s.size()==64&&std::all_of(s.begin(),s.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');});}
std::string digestFile(int fd,std::uint64_t bytes){if(lseek(fd,0,SEEK_SET)<0)return {};Digest md(EVP_MD_CTX_new(),EVP_MD_CTX_free);if(!md||EVP_DigestInit_ex(md.get(),EVP_sha256(),nullptr)!=1)return {};std::array<unsigned char,65536>b{};while(bytes){auto n=static_cast<std::size_t>(std::min<std::uint64_t>(bytes,b.size()));if(!readAll(fd,b.data(),n)||EVP_DigestUpdate(md.get(),b.data(),n)!=1)return {};bytes-=n;}Hash h{};unsigned n=0;if(!atEnd(fd)||EVP_DigestFinal_ex(md.get(),h.data(),&n)!=1||n!=h.size())return {};return hex(h.data(),h.size());}
bool configPrivate(const std::string& path){
    auto p=parent(path);if(!p||!privateDir(p->dir.n))return false;struct stat s{};auto f=input(*p,s,1024*1024);if(f.n<0||(s.st_mode&0777)!=0600||s.st_size<32)return false;
    const auto size=static_cast<std::size_t>(std::min<off_t>(s.st_size,4096));std::array<unsigned char,4096>b{};if(!readAll(f.n,b.data(),size))return false;
    std::string_view h(reinterpret_cast<const char*>(b.data()),size);while(!h.empty()){auto end=h.find('\n');if(end==h.npos)return false;auto line=h.substr(0,end);h.remove_prefix(end+1);while(!line.empty()&&(line.front()==' '||line.front()=='\t'||line.front()=='\r'))line.remove_prefix(1);while(!line.empty()&&(line.back()==' '||line.back()=='\t'||line.back()=='\r'))line.remove_suffix(1);if(line.empty()||line.front()=='#'||line.front()==';')continue;return line=="RCLONE_ENCRYPT_V0:";}return false;
}
// rclone 1.60 (Mint-era) has listremotes --long, but not JSON/encryption-check.
// All RCLONE environment overrides are stripped. A successful listing of the
// strictly encrypted config must contain exactly one matching named direct backend.
bool providerListingImpl(std::string_view listing,std::string_view alias){
    if(listing.empty()||listing.size()>65536)return false;
    std::istringstream stream{std::string(listing)};std::string line;unsigned matches=0;while(std::getline(stream,line)){std::istringstream row(line);std::string name,type;if(!(row>>name>>type))continue;if(name!=std::string(alias)+":")continue;if(type!="drive"&&type!="dropbox"&&type!="pcloud")return false;++matches;}return matches==1;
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
bool cloudRemoteListing(std::string_view data,std::string_view alias){
#if defined(__linux__)
    return providerListingImpl(data,alias);
#else
    (void)data;(void)alias;return false;
#endif
}
bool cloudRemoteProvider(std::string_view data,std::string_view alias){
#if defined(__linux__)
    auto j=parseJson(data);if(!j||!json_object_is_type(j.get(),json_type_array)||json_object_array_length(j.get())>128)return false;unsigned found=0;for(std::size_t i=0;i<json_object_array_length(j.get());++i){auto* item=json_object_array_get_idx(j.get(),i);if(!json_object_is_type(item,json_type_object))return false;auto name=field(item,"name");if(name==alias||name==std::string(alias)+":"){auto type=field(item,"type");if(field(item,"source")!="file"||(type!="drive"&&type!="dropbox"&&type!="pcloud"))return false;++found;}}return found==1;
#else
    (void)data;(void)alias;return false;
#endif
}
int runCloudAccountCheck(const std::string& config,const std::string& remote,std::istream& in,std::ostream& out,const std::function<bool()>& cancelled){
#if defined(__linux__)
    if(!ordinary()||!validCloudRemote(remote)||!trusted("/usr/bin/rclone")||!trusted("/usr/bin/secret-tool")||!configPrivate(config)){out<<"Account check requires trusted rclone, Secret Service, private encrypted configuration and named folder.\n";return 4;}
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
int runCloudTransfer(bool upload,const std::string& file,const std::string& key,const std::string& config,const std::string& remote,const std::string& expected,std::istream& in,std::ostream& out,const std::function<bool()>& cancelled){
#if defined(__linux__)
    auto refuse=[&]{out<<"Cloud transfer not verified. Keep local backup; any remote partial object must be reviewed, never automatically deleted.\n";return 4;};
    if(!ordinary()||!validCloudRemote(remote)||(upload?!expected.empty():!validHash(expected))||!trusted("/usr/bin/rclone")||!trusted("/usr/bin/secret-tool")||!configPrivate(config)){out<<"Requires distro-owned rclone and secret-tool, a private encrypted configuration and a named destination. No connection attempted.\n";return 4;}
    auto kp=parent(key),fp=parent(file);if(!kp||!fp||!privateDir(kp->dir.n)||!privateDir(fp->dir.n))return refuse();struct stat ks{},ss{};Key secret;auto kf=input(*kp,ks,32);if(kf.n<0||(ks.st_mode&0777)!=0600||ks.st_size!=32||!readAll(kf.n,secret.bytes.data(),32)||!atEnd(kf.n))return refuse();
    const auto alias=remote.substr(0,remote.find(':'));std::string object=remote,hash;Fd source;std::uint64_t bytes=0;Hash verified{};
    if(upload){source=input(*fp,ss,cap+44);if(source.n<0||(ss.st_mode&0777)!=0600||ss.st_size<44||(ks.st_dev==ss.st_dev&&ks.st_ino==ss.st_ino)||!crypt(source.n,-1,secret,static_cast<std::uint64_t>(ss.st_size),false,verified,cancelled)||!stable(source.n,*fp,ss))return refuse();bytes=static_cast<std::uint64_t>(ss.st_size);hash=digestFile(source.n,bytes);std::array<unsigned char,16> id{};if(hash.empty()||RAND_bytes(id.data(),static_cast<int>(id.size()))!=1)return refuse();object+="/sp-"+hex(id.data(),id.size())+".spc";}else if(!absent(*fp))return refuse();
    out<<(upload?"Upload an authenticated encrypted archive to a new object; verify complete remote readback.\n":"Download a specific encrypted object, verify pinned SHA256 and authentication, publish a new local archive.\n")<<"Cloud object: "<<object<<"\nLocal archive: "<<file<<"\nType "<<(upload?"UPLOAD ENCRYPTED":"FETCH ENCRYPTED")<<'\n'<<std::flush;std::string answer;if(!std::getline(in,answer)||answer!=(upload?"UPLOAD ENCRYPTED":"FETCH ENCRYPTED"))return 2;
    const std::vector<std::string> base{"--config",config,"--ask-password=false","--password-command","/usr/bin/secret-tool lookup application syspulse-cloud profile "+alias,"--retries","1","--low-level-retries","2","--contimeout","15s","--timeout","60s","--transfers","1","--checkers","1"};
    auto invoke=[&](std::vector<std::string> a,const Receive& receive){if(!configPrivate(config)||(cancelled&&cancelled()))return false;a.insert(a.end(),base.begin(),base.end());return rclone(std::move(a),receive,cancelled);};
    std::string data;auto collect=[&](const unsigned char* p,std::size_t n){if(n>65536-data.size())return false;data.append(reinterpret_cast<const char*>(p),n);return true;};
    if(!invoke({"listremotes","--long"},collect)||!providerListingImpl(data,alias))return refuse();
    data.clear();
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
    (void)upload;(void)file;(void)key;(void)config;(void)remote;(void)expected;(void)in;(void)cancelled;out<<"Unavailable on this OS.\n";return 4;
#endif
}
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
bool parseReceipt(const std::string& s,LocalReceipt& r){std::istringstream in(s);std::string line;if(!std::getline(in,line)||line!="SPRECEIPT1"||!std::getline(in,line)||!decimal(line,r.epoch)||!r.epoch||!std::getline(in,r.object)||!std::getline(in,r.hash)||!validHash(r.hash)||in.peek()!=std::char_traits<char>::eof())return false;return r.object.size()==39&&r.object.rfind("sp-",0)==0&&r.object.substr(35)==".spc"&&std::all_of(r.object.begin()+3,r.object.begin()+35,[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');});}
bool lastReceipt(const Parent& pp,LocalReceipt& latest){DirStream ds(pp.dir.n);if(!ds.p)return false;const auto prefix=pp.leaf+".receipt-";unsigned count=0;errno=0;while(auto* e=readdir(ds.p)){std::string name=e->d_name;if(name.rfind(prefix,0)!=0){errno=0;continue;}if(++count>4096)return false;Parent p{Fd(dup(pp.dir.n)),name};struct stat st{};auto f=input(p,st,16384);LocalReceipt r;if(f.n<0||(st.st_mode&0777)!=0600||!parseReceipt(boundedText(f.n,st.st_size),r)||!stable(f.n,p,st))return false;if(r.epoch>latest.epoch)latest=r;else if(r.epoch==latest.epoch)return false;errno=0;}return errno==0;}
bool verifiedLocalReceipt(const LocalProfile& p,const LocalReceipt& r,const std::function<bool()>& stop){auto a=parent(p.workspace+"/"+r.object);if(!a)return false;struct stat st{};auto fd=input(*a,st,cap+44);if(fd.n<0||digestFile(fd.n,static_cast<std::uint64_t>(st.st_size))!=r.hash||!stable(fd.n,*a,st))return false;std::istringstream yes("VERIFY FILE\n");std::ostringstream hidden;return runCloudBackup(CloudBackupAction::Verify,p.workspace+"/"+r.object,p.key,"",yes,hidden,stop)==0;}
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
int runCloudLocalProfile(const std::string& path,std::ostream& out,const std::function<bool()>& stop){
#if defined(__linux__)
    auto refuse=[&]{out<<"Local profile not completed; preserve prior archives and receipts.\n";return 4;};
    auto pp=parent(path);if(!ordinary()||!pp||!privateDir(pp->dir.n)||!treePart(pp->leaf)||pp->leaf.size()>64)return refuse();struct stat st{};auto lock=input(*pp,st,16384);if(lock.n<0||(st.st_mode&0777)!=0600||flock(lock.n,LOCK_EX|LOCK_NB))return refuse();LocalProfile p;if(!parseProfile(boundedText(lock.n,st.st_size),p)||!stable(lock.n,*pp,st)||!profileIdentity(p,*pp,false))return refuse();
    LocalReceipt last;if(!lastReceipt(*pp,last))return refuse();const auto now=std::time(nullptr);if(now<=0||last.epoch>static_cast<std::uint64_t>(now))return refuse();if(last.epoch){if(!verifiedLocalReceipt(p,last,stop))return refuse();if(static_cast<std::uint64_t>(now)-last.epoch<p.hours*3600){out<<"Not due: last local backup independently authenticated.\n";return 0;}}
    if(stop&&stop())return refuse();
    std::array<unsigned char,16>b{};if(RAND_bytes(b.data(),b.size())!=1)return refuse();const auto id=hex(b.data(),b.size());const auto object="sp-"+id+".spc";const auto archive=p.workspace+"/"+object;std::istringstream yes("SEAL TREE\n");std::ostringstream hidden;if(runCloudTree(true,p.source,p.key,archive,yes,hidden,stop)!=0||!stable(lock.n,*pp,st)||!profileIdentity(p,*pp,false))return refuse();
    auto ap=parent(archive);struct stat as{};if(!ap)return refuse();auto af=input(*ap,as,cap+44);if(af.n<0)return refuse();const auto hash=digestFile(af.n,static_cast<std::uint64_t>(as.st_size));const auto finished=std::time(nullptr);LocalReceipt receipt{static_cast<std::uint64_t>(finished),object,hash};if(finished<now||hash.empty()||!stable(af.n,*ap,as)||!verifiedLocalReceipt(p,receipt,stop))return refuse();Parent rp{Fd(dup(pp->dir.n)),pp->leaf+".receipt-"+id};if(!newText(rp,"SPRECEIPT1\n"+std::to_string(receipt.epoch)+"\n"+object+"\n"+hash+"\n"))return refuse();out<<"Scheduled local archive authenticated and append-only receipt recorded. No network used.\n";return 0;
#else
    (void)path;(void)out;(void)stop;return 4;
#endif
}

std::string cloudBackupReadiness(){return "User-owned cloud backup foundation: local encrypted file and bounded compressed/deduplicated directory snapshots and new-file/tree recovery. Experimental direct Google Drive, Dropbox and pCloud transport requires preconfigured encrypted rclone and Secret Service; no live provider qualified. Sync.com and Proton Drive not enabled. No Central Backup Vault dependency. Local due-check profile runner available; no automatic timer installation, cloud scheduling or account setup in this build.";}
}
