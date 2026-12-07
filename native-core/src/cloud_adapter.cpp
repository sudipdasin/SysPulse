// SPDX-License-Identifier: GPL-3.0-or-later
#include "cloud_adapter.hpp"
#if defined(__linux__)
#include <algorithm>
#include <array>
#include <chrono>
#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <thread>
#include <utility>
#include <fcntl.h>
#include <elf.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/file.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <linux/fs.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <archive.h>
#include <archive_entry.h>
#include <openssl/evp.h>
#include <openssl/crypto.h>
#include <json-c/json.h>
namespace syspulse::native::adapter {
namespace {
using Str=std::string;using Args=std::vector<Str>;using Clock=std::chrono::steady_clock;namespace fs=std::filesystem;
constexpr std::size_t binaryCap=200000000;
constexpr const char* vendorSigners="FBF737ECE9F8AB18604BD2AC93935E02FF3B54FA E3B358DC858FB307F48170B9CB0DBEBC5F32C81D";
struct Fd{int n=-1;explicit Fd(int x=-1):n(x){}~Fd(){if(n>=0)close(n);}Fd(const Fd&)=delete;Fd& operator=(const Fd&)=delete;Fd(Fd&& x)noexcept:n(std::exchange(x.n,-1)){}Fd& operator=(Fd&&x)noexcept{if(this!=&x){if(n>=0)close(n);n=std::exchange(x.n,-1);}return *this;}};
struct Scope{Stop stop;Clock::time_point deadline=Clock::now()+std::chrono::minutes(15);bool cancelled()const{return (stop&&stop())||Clock::now()>=deadline;}};
static bool ordinary(){return getuid()!=0&&getuid()==geteuid()&&getgid()==getegid();}
static bool trusted(const Str& path){struct stat st{};return !lstat(path.c_str(),&st)&&S_ISREG(st.st_mode)&&st.st_uid==0&&!(st.st_mode&0022)&&(st.st_mode&0111);}
static bool ownedDir(const Str&p,bool exact=true){struct stat st{};return !lstat(p.c_str(),&st)&&S_ISDIR(st.st_mode)&&st.st_uid==getuid()&&(exact?(st.st_mode&07777)==0700:!(st.st_mode&07022));}
static bool missing(const Str&p){struct stat st{};return lstat(p.c_str(),&st)<0&&errno==ENOENT;}
static bool makeDir(const Str&p){if(mkdir(p.c_str(),0700)&&errno!=EEXIST)return false;return ownedDir(p);}
static bool writeAll(int fd,const unsigned char*p,std::size_t n){while(n){auto r=write(fd,p,n);if(r<0&&errno==EINTR)continue;if(r<=0)return false;p+=r;n-=static_cast<std::size_t>(r);}return true;}
static bool syncDir(const Str&p){Fd fd(open(p.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));return fd.n>=0&&fsync(fd.n)==0;}
static Fd privateFile(const Str&p,mode_t mode,std::size_t cap,struct stat&st){Fd fd(open(p.c_str(),O_RDONLY|O_NONBLOCK|O_NOFOLLOW|O_CLOEXEC));if(fd.n<0||fstat(fd.n,&st)||!S_ISREG(st.st_mode)||st.st_uid!=getuid()||st.st_nlink!=1||(st.st_mode&07777)!=mode||st.st_size<0||static_cast<std::uint64_t>(st.st_size)>cap)return Fd{};return fd;}
static bool unchanged(const Str&p,int fd,const struct stat&st){struct stat a{},b{};return !fstat(fd,&a)&&!lstat(p.c_str(),&b)&&a.st_dev==st.st_dev&&a.st_ino==st.st_ino&&a.st_size==st.st_size&&a.st_mode==st.st_mode&&a.st_uid==st.st_uid&&a.st_nlink==st.st_nlink&&a.st_mtim.tv_sec==st.st_mtim.tv_sec&&a.st_mtim.tv_nsec==st.st_mtim.tv_nsec&&a.st_ctim.tv_sec==st.st_ctim.tv_sec&&a.st_ctim.tv_nsec==st.st_ctim.tv_nsec&&b.st_dev==a.st_dev&&b.st_ino==a.st_ino;}
static std::optional<Str> readPrivate(const Str&p,std::size_t cap,mode_t mode=0600){struct stat st{};auto fd=privateFile(p,mode,cap,st);if(fd.n<0)return {};Str s(static_cast<std::size_t>(st.st_size),'\0');std::size_t pos=0;while(pos<s.size()){auto r=read(fd.n,s.data()+pos,s.size()-pos);if(r<0&&errno==EINTR)continue;if(r<=0)return {};pos+=static_cast<std::size_t>(r);}char c;ssize_t n;do{n=read(fd.n,&c,1);}while(n<0&&errno==EINTR);if(n!=0||!unchanged(p,fd.n,st))return {};return s;}
static bool create(const Str&p,const Str&content,mode_t mode=0600){Fd fd(open(p.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,mode));if(fd.n<0)return false;bool ok=fchmod(fd.n,mode)==0&&writeAll(fd.n,reinterpret_cast<const unsigned char*>(content.data()),content.size())&&fsync(fd.n)==0;if(!ok)unlink(p.c_str());return ok;}
static bool hex(const Str&s,std::size_t n,bool upper=false){return s.size()==n&&std::all_of(s.begin(),s.end(),[&](char c){return (c>='0'&&c<='9')||(upper?(c>='A'&&c<='F'):(c>='a'&&c<='f'));});}
static Str digest(const Str&p,mode_t mode,std::size_t cap,const Scope&scope){struct stat st{};auto fd=privateFile(p,mode,cap,st);if(fd.n<0||st.st_size<=0)return {};std::unique_ptr<EVP_MD_CTX,decltype(&EVP_MD_CTX_free)> ctx(EVP_MD_CTX_new(),EVP_MD_CTX_free);if(!ctx||EVP_DigestInit_ex(ctx.get(),EVP_sha256(),nullptr)!=1)return {};std::array<unsigned char,65536> buf{};std::size_t remaining=static_cast<std::size_t>(st.st_size);while(remaining){if(scope.cancelled())return {};auto n=read(fd.n,buf.data(),std::min(buf.size(),remaining));if(n<0&&errno==EINTR)continue;if(n<=0||EVP_DigestUpdate(ctx.get(),buf.data(),static_cast<std::size_t>(n))!=1)return {};remaining-=static_cast<std::size_t>(n);}unsigned char c;ssize_t n;do{n=read(fd.n,&c,1);}while(n<0&&errno==EINTR);unsigned char h[32];unsigned len=0;if(n!=0||!unchanged(p,fd.n,st)||EVP_DigestFinal_ex(ctx.get(),h,&len)!=1||len!=32)return {};const char* digits="0123456789abcdef";Str out;for(auto v:h){out+=digits[v>>4];out+=digits[v&15];}return out;}
static std::optional<std::array<unsigned,3>> ver(const Str&s){std::array<unsigned,3> v{};std::size_t p=0;for(size_t i=0;i<3;++i){auto start=p;while(p<s.size()&&s[p]>='0'&&s[p]<='9')++p;if(p==start||p-start>3||(p-start>1&&s[start]=='0'))return {};for(auto j=start;j<p;++j)v[i]=v[i]*10+static_cast<unsigned>(s[j]-'0');if(i<2){if(p==s.size()||s[p++]!='.')return {};}}if(p!=s.size()||v[0]==0)return {};return v;}
static bool aboveFloor(const Str&s){auto v=ver(s);return v&&*v>=std::array<unsigned,3>{1,76,0};}
static bool ge(const Str&a,const Str&b){auto x=ver(a),y=ver(b);return x&&y&&*x>=*y;}
static Str home(){const char* h=std::getenv("HOME");if(!h||h[0]!='/'||!ownedDir(h,false))return {};Str p=h;if(p.size()>3000||p.find('\n')!=Str::npos||p.find('\r')!=Str::npos)return {};return p;}
static Args environment(bool browser){Args out={"PATH=/usr/bin:/bin","LC_ALL=C"};for(const char* n:{"HOME","XDG_RUNTIME_DIR","DBUS_SESSION_BUS_ADDRESS"})if(auto* v=std::getenv(n))out.emplace_back(Str(n)+"="+v);if(browser)for(const char* n:{"DISPLAY","WAYLAND_DISPLAY","XAUTHORITY","XDG_CURRENT_DESKTOP","XDG_SESSION_TYPE"})if(auto* v=std::getenv(n))out.emplace_back(Str(n)+"="+v);return out;}
// Direct argv spawn with clean environment, closed inherited descriptors,
// bounded lifetime, process-group cancellation and a caller-owned output limit.
static bool execute(const Str& exe,Args args,Args env,const Receive& receive,const Scope&scope,int seconds=45,bool browser=false){
    if(scope.cancelled())return false;
    args.insert(args.begin(),exe);std::vector<char*> av,ev;for(auto& a:args)av.push_back(a.data());av.push_back(nullptr);for(auto& e:env)ev.push_back(e.data());ev.push_back(nullptr);
    int f[2];if(pipe2(f,O_CLOEXEC))return false;Fd rd(f[0]),wr(f[1]);if(rd.n<3||wr.n<3)return false;int flags=fcntl(rd.n,F_GETFL);if(flags<0||fcntl(rd.n,F_SETFL,flags|O_NONBLOCK))return false;
    // Only async-signal-safe operations between fork and exec; all argv/env
    // storage was built in the parent. The child-only umask preserves the old
    // helper's privacy without changing the GUI process-wide umask.
    const char* path=exe.c_str();auto* argv=av.data();auto* envp=ev.data();const int writeFd=wr.n;
    pid_t pid=fork();if(pid<0)return false;if(pid==0){
        if(setpgid(0,0))_exit(126);
        umask(0077);const struct rlimit core{0,0};if(setrlimit(RLIMIT_CORE,&core))_exit(126);
        int nullIn=open("/dev/null",O_RDONLY);int nullOut=open("/dev/null",O_WRONLY);
        if(nullIn<0||nullOut<0||dup2(nullIn,0)<0||dup2(writeFd,1)<0||dup2(nullOut,2)<0)_exit(126);
        if(syscall(SYS_close_range,3u,~0u,0u)<0)_exit(126);
        execve(path,argv,envp);_exit(127);
    }
    // A successful child setpgid may race with the parent call; either way the
    // child refuses to execute if it could not establish its own group.
    (void)setpgid(pid,pid);wr=Fd{};
    auto deadline=std::min(scope.deadline,Clock::now()+std::chrono::seconds(seconds));bool ok=true,eof=false,exited=false;int status=0;std::array<unsigned char,65536> buf{};
    while(!exited||!eof){if(scope.cancelled()||Clock::now()>=deadline){ok=false;break;}if(!eof){pollfd p{rd.n,POLLIN|POLLHUP,0};int r=poll(&p,1,100);if(r<0&&errno!=EINTR){ok=false;break;}if(r>0){auto n=read(rd.n,buf.data(),buf.size());if(n==0)eof=true;else if(n>0){bool accepted=false;try{accepted=receive(buf.data(),static_cast<std::size_t>(n));}catch(...){accepted=false;}if(browser)OPENSSL_cleanse(buf.data(),static_cast<std::size_t>(n));if(!accepted){ok=false;break;}}else if(errno!=EINTR&&errno!=EAGAIN){ok=false;break;}}}else std::this_thread::sleep_for(std::chrono::milliseconds(20));if(!exited){auto w=waitpid(pid,&status,WNOHANG);if(w==pid)exited=true;else if(w<0&&errno!=EINTR){ok=false;break;}}}
    if(!ok){kill(-pid,SIGKILL);if(!exited)while(waitpid(pid,&status,0)<0&&errno==EINTR){}return false;}return exited&&WIFEXITED(status)&&WEXITSTATUS(status)==0;
}
static std::optional<Str> capture(const Str&exe,Args args,Args env,const Scope&scope,int seconds=45,std::size_t cap=262144){Str s;auto recv=[&](const unsigned char*p,std::size_t n){if(n>cap-s.size())return false;s.append(reinterpret_cast<const char*>(p),n);return true;};if(!execute(exe,std::move(args),std::move(env),recv,scope,seconds))return {};return s;}
static bool command(const Str&exe,Args args,const Scope&scope,int seconds=45){return trusted(exe)&&capture(exe,std::move(args),environment(false),scope,seconds).has_value();}
struct Temp{Str path;explicit Temp(const Str&root){Str p=root+"/.stage.XXXXXXXX";std::vector<char> buf(p.begin(),p.end());buf.push_back(0);auto* r=mkdtemp(buf.data());if(r)path=r;}~Temp(){if(!path.empty()){std::error_code ec;fs::remove_all(path,ec);}}};
struct State{Str active="none",previous="none",highest="none";};
static std::optional<State> load(const Str&root){State s;const auto p=root+"/active";if(missing(p))return s;auto text=readPrivate(p,128);if(!text||text->empty()||text->back()!='\n')return {};std::istringstream in(*text);Str extra;if(!std::getline(in,s.active)||!std::getline(in,s.previous)||!std::getline(in,s.highest)||std::getline(in,extra)||!aboveFloor(s.active)||!aboveFloor(s.highest)||!ge(s.highest,s.active))return {};if(s.previous!="none"&&(!aboveFloor(s.previous)||s.previous==s.active||!ge(s.highest,s.previous)))return {};return s;}
static bool nativeBinary(const Str&p){
#ifdef SYSPULSE_ADAPTER_FIXTURE
    // Synthetic executable is intentionally a development-only script.
    (void)p;return true;
#else
    struct stat st{};auto fd=privateFile(p,0500,binaryCap,st);if(fd.n<0||st.st_size<static_cast<off_t>(sizeof(Elf64_Ehdr)))return false;
    Elf64_Ehdr h{};if(read(fd.n,&h,sizeof h)!=static_cast<ssize_t>(sizeof h))return false;
    return h.e_ident[EI_MAG0]==ELFMAG0&&h.e_ident[EI_MAG1]==ELFMAG1&&h.e_ident[EI_MAG2]==ELFMAG2&&h.e_ident[EI_MAG3]==ELFMAG3&&h.e_ident[EI_CLASS]==ELFCLASS64&&h.e_ident[EI_DATA]==ELFDATA2LSB&&h.e_ident[EI_VERSION]==EV_CURRENT&&h.e_machine==EM_X86_64&&(h.e_type==ET_EXEC||h.e_type==ET_DYN)&&unchanged(p,fd.n,st);
#endif
}
static bool slot(const Str&root,const Str&v,const Scope&scope){if(!aboveFloor(v))return false;const auto d=root+"/v"+v;if(!ownedDir(d))return false;auto h=readPrivate(d+"/sha256",65);return h&&h->size()==65&&h->back()=='\n'&&hex(h->substr(0,64),64)&&nativeBinary(d+"/rclone")&&digest(d+"/rclone",0500,binaryCap,scope)==h->substr(0,64);}
static bool publishState(const Str&root,const State&s){Temp t(root);if(t.path.empty())return false;const auto p=t.path+"/active";if(!create(p,s.active+'\n'+s.previous+'\n'+s.highest+'\n')||!syncDir(t.path))return false;if(rename(p.c_str(),(root+"/active").c_str()))return false;return syncDir(root);}
static bool say(const Receive&r,const Str&s){return r(reinterpret_cast<const unsigned char*>(s.data()),s.size());}
static bool lock(Fd& fd,const Str&root,bool shared,const Scope&scope){Str p=root+"/lock";if(missing(p)){Fd first(open(p.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600));if(first.n>=0&&fchmod(first.n,0600))return false;}fd=Fd(open(p.c_str(),O_RDWR|O_NONBLOCK|O_NOFOLLOW|O_CLOEXEC));struct stat st{};if(fd.n<0||fstat(fd.n,&st)||!S_ISREG(st.st_mode)||st.st_uid!=getuid()||st.st_nlink!=1||(st.st_mode&07777)!=0600||st.st_size!=0)return false;auto end=Clock::now()+std::chrono::seconds(30);while(flock(fd.n,(shared?LOCK_SH:LOCK_EX)|LOCK_NB)){if((errno!=EWOULDBLOCK&&errno!=EAGAIN&&errno!=EINTR)||scope.cancelled()||Clock::now()>=end)return false;std::this_thread::sleep_for(std::chrono::milliseconds(50));}return true;}
using Fetch=std::function<bool(const Str&,const Str&,std::size_t)>;
static bool download(const Str&url,const Str&dest,std::size_t cap,const Scope&scope){if(!trusted("/usr/bin/curl"))return false;Fd fd(open(dest.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600));if(fd.n<0)return false;std::size_t size=0;auto recv=[&](const unsigned char*p,std::size_t n){if(n>cap-size)return false;if(!writeAll(fd.n,p,n))return false;size+=n;return true;};auto ok=fchmod(fd.n,0600)==0&&execute("/usr/bin/curl",{"--disable","--noproxy","*","--proto","=https","--proto-redir","=https","--max-redirs","0","--connect-timeout","15","--max-time","180","--max-filesize",std::to_string(cap),"--fail","--silent","--show-error",url},environment(false),recv,scope,185)&&size>0&&fsync(fd.n)==0;if(!ok)unlink(dest.c_str());return ok;}
static std::optional<Str> verifyManifest(const Str&stage,const Str&signers,const Scope&scope){const Str gpg="/usr/bin/gpg",keydir=stage+"/gnupg",signedFile=stage+"/signed",plain=stage+"/plain";auto text=readPrivate(signedFile,1048576);if(!text||text->rfind("-----BEGIN PGP SIGNED MESSAGE-----\n",0)!=0||!trusted(gpg))return {};
    // Public-key-only import/export avoids starting a private-key agent (and its
    // Unix socket path limit) inside deeply nested private staging directories.
    // Still use GPG verification, not gpgv's different expiration/revocation policy.
    const Str ring=stage+"/verification.gpg";
    Args prefix={"--homedir",keydir,"--batch","--no-tty","--no-options","--no-auto-key-retrieve","--no-autostart"};Args args=prefix;args.insert(args.end(),{"--import-options","import-export","--output",ring,"--import",stage+"/keys"});if(!capture(gpg,args,environment(false),scope,45))return {};
    args=prefix;args.insert(args.end(),{"--no-default-keyring","--keyring",ring,"--status-fd","1","--output",plain,"--decrypt",signedFile});auto status=capture(gpg,args,environment(false),scope,45,131072);if(!status)return {};
    std::istringstream rows(*status);Str line;unsigned valid=0;std::set<Str> allowed;std::istringstream signerRows(signers);while(signerRows>>line)allowed.insert(line);
    while(std::getline(rows,line)){std::istringstream words(line);Str prefixWord,kind;words>>prefixWord>>kind;if(prefixWord!="[GNUPG:]")return {};if(kind=="BADSIG"||kind=="ERRSIG"||kind=="REVKEYSIG"||kind=="EXPKEYSIG"||kind=="EXPSIG"||kind=="KEYREVOKED"||kind=="NO_PUBKEY"||kind=="FAILURE")return {};if(kind=="VALIDSIG"){std::vector<Str> fields;Str word;while(words>>word)fields.push_back(word);if(fields.size()<9||!hex(fields[0],40,true)||!allowed.count(fields[0])||(fields[7]!="8"&&fields[7]!="9"&&fields[7]!="10"))return {};if(++valid!=1)return {};}}
    if(valid!=1)return {};
    // GPG creates output using its own process umask; private stage contains it.
    Fd fd(open(plain.c_str(),O_RDONLY|O_NONBLOCK|O_NOFOLLOW|O_CLOEXEC));struct stat st{};if(fd.n<0||fstat(fd.n,&st)||!S_ISREG(st.st_mode)||st.st_uid!=getuid()||st.st_nlink!=1||fchmod(fd.n,0600))return {};auto verified=readPrivate(plain,1048576);if(!verified||verified->empty())return {};return verified;
}
static std::optional<Str> manifestHash(const Str&text,const Str&filename){std::istringstream rows(text);Str line,hash;unsigned found=0;while(std::getline(rows,line)){std::istringstream w(line);Str h,n,extra;if(!(w>>h>>n)||(w>>extra))continue;if(n==filename||n=="*"+filename){if(!hex(h,64)||++found!=1)return {};hash=h;}}return found==1?std::optional<Str>(hash):std::nullopt;}
static bool extract(const Str&zip,const Str&entry,const Str&dest,const Scope&scope){std::unique_ptr<archive,decltype(&archive_read_free)> a(archive_read_new(),archive_read_free);if(!a||archive_read_support_filter_none(a.get())!=ARCHIVE_OK||archive_read_support_format_zip(a.get())!=ARCHIVE_OK||archive_read_open_filename(a.get(),zip.c_str(),65536)!=ARCHIVE_OK)return false;
    Fd out(open(dest.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600));if(out.n<0)return false;archive_entry* e=nullptr;unsigned found=0,entries=0;int rc;std::array<unsigned char,65536> buf{};while((rc=archive_read_next_header(a.get(),&e))==ARCHIVE_OK){if(scope.cancelled()||++entries>2048)return false;const char* name=archive_entry_pathname(e);if(!name)return false;if(entry!=name){if(archive_read_data_skip(a.get())!=ARCHIVE_OK)return false;continue;}if(++found!=1||archive_entry_filetype(e)!=AE_IFREG||archive_entry_symlink(e)||archive_entry_hardlink(e)||!archive_entry_size_is_set(e)||archive_entry_size(e)<=0||static_cast<std::uint64_t>(archive_entry_size(e))>binaryCap)return false;std::size_t size=0;while(true){if(scope.cancelled())return false;auto n=archive_read_data(a.get(),buf.data(),buf.size());if(n==0)break;if(n<0||static_cast<std::size_t>(n)>binaryCap-size||!writeAll(out.n,buf.data(),static_cast<std::size_t>(n)))return false;size+=static_cast<std::size_t>(n);}if(size!=static_cast<std::size_t>(archive_entry_size(e)))return false;}
    return rc==ARCHIVE_EOF&&found==1&&fchmod(out.n,0500)==0&&fsync(out.n)==0;
}
static bool smoke(const Str&bin,const Str&version,const Str&work,const Scope&scope){if(!makeDir(work+"/home")||!makeDir(work+"/local")||!makeDir(work+"/remote"))return false;Args env={"PATH=/usr/bin:/bin","LC_ALL=C","HOME="+work+"/home"};const Str config=work+"/home/config";auto run=[&](Args args,bool encrypted=false,std::size_t cap=262144){auto vars=env;if(encrypted)vars.emplace_back("RCLONE_CONFIG_PASS="+Str(64,'0'));Args av={"--config",config,"--ask-password=false"};av.insert(av.end(),args.begin(),args.end());return capture(bin,av,vars,scope,45,cap);};auto v=run({"version"});if(!v||v->substr(0,v->find('\n'))!="rclone v"+version)return false;auto providers=run({"config","providers"},false,2*1024*1024);if(!providers)return false;std::unique_ptr<json_object,decltype(&json_object_put)> j(json_tokener_parse(providers->c_str()),json_object_put);if(!j||!json_object_is_type(j.get(),json_type_array))return false;std::set<Str> names;for(std::size_t i=0;i<json_object_array_length(j.get());++i){json_object* x=nullptr;auto* obj=json_object_array_get_idx(j.get(),i);if(obj&&json_object_object_get_ex(obj,"Name",&x)&&json_object_is_type(x,json_type_string))names.insert(json_object_get_string(x));}for(auto backend:{"drive","onedrive","box","pcloud","dropbox"})if(!names.count(backend))return false;
    if(!create(config,"RCLONE_ENCRYPT_V0:\nAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA5gX9b+PmA+UBVM8jF2RjkHUDZaIF8szJZ4rRhTyU3+Ncr7cT+wn8ZIaNM8tT532JYbM10Q==\n")||!run({"config","create","spfixture","local","--non-interactive","--no-output"},true))return false;
    auto enc=readPrivate(config,1048576);if(!enc||enc->rfind("RCLONE_ENCRYPT_V0:\n",0)!=0||enc->find("\n[spfixture]\n")!=Str::npos)return false;auto remotes=run({"listremotes","--long"},true);if(!remotes)return false;std::istringstream list(*remotes);Str line;bool ok=false;while(std::getline(list,line)){std::istringstream w(line);Str name,type,extra;if(w>>name>>type&&!(w>>extra)&&name=="spfixture:"&&type=="local")ok=true;}if(!ok)return false;
    const Str source=work+"/local/source",remote=work+"/remote/object",restored=work+"/local/restored",sample="SysPulse adapter synthetic qualification\n";
    if(!create(source,sample)||!run({"copyto",source,remote,"--immutable"},true))return false;
    auto readback=run({"cat",remote},true,4096);if(!readback||*readback!=sample||!run({"copyto",remote,restored,"--immutable"},true))return false;
    // rclone may create readback with 0644 inside the private staging tree.
    Fd fd(open(restored.c_str(),O_RDONLY|O_NONBLOCK|O_NOFOLLOW|O_CLOEXEC));struct stat st{};if(fd.n<0||fstat(fd.n,&st)||!S_ISREG(st.st_mode)||st.st_uid!=getuid()||st.st_nlink!=1||fchmod(fd.n,0600))return false;auto result=readPrivate(restored,4096);return result&&*result==sample;
}
static bool update(const Str&root,const Receive&receive,const Scope&scope,const Fetch&fetch,const Str&signers){auto state=load(root);if(!state||(state->active!="none"&&!slot(root,state->active,scope)))return say(receive,"Adapter: invalid state or active integrity failure; rollback required.\n")&&false;Temp t(root);if(t.path.empty()||!makeDir(t.path+"/gnupg")||!makeDir(t.path+"/candidate")||!makeDir(t.path+"/smoke"))return false;
    if(!fetch("https://downloads.rclone.org/version.txt",t.path+"/version",4096))return false;
    auto latest=readPrivate(t.path+"/version",4096);if(!latest)return false;while(!latest->empty()&&latest->back()=='\n')latest->pop_back();if(latest->rfind("rclone v",0)==0)latest->erase(0,8);else if(latest->rfind("v",0)==0)latest->erase(0,1);if(!aboveFloor(*latest))return false;
    if(state->highest!="none"&&ge(state->highest,*latest))return say(receive,"Adapter: no newer admissible release ("+state->active+").\n");
    const auto base="https://downloads.rclone.org/v"+*latest+"/",name="rclone-v"+*latest+"-linux-amd64.zip",zip=t.path+"/archive.zip",bin=t.path+"/candidate/rclone";
    if(!fetch("https://rclone.org/KEYS",t.path+"/keys",262144)||!fetch(base+"SHA256SUMS",t.path+"/signed",1048576))return false;
    auto plaintext=verifyManifest(t.path,signers,scope);if(!plaintext)return say(receive,"Adapter: release signature refused.\n")&&false;auto expected=manifestHash(*plaintext,name);if(!expected||!fetch(base+name,zip,150000000)||digest(zip,0600,150000000,scope)!=*expected)return false;
    if(!extract(zip,"rclone-v"+*latest+"-linux-amd64/rclone",bin,scope)||!nativeBinary(bin)||!smoke(bin,*latest,t.path+"/smoke",scope))return say(receive,"Adapter: candidate smoke or archive admission failed; old version retained.\n")&&false;
    auto hash=digest(bin,0500,binaryCap,scope);if(hash.empty()||!create(t.path+"/candidate/sha256",hash+'\n')||!syncDir(t.path+"/candidate")||scope.cancelled())return false;const auto dest=root+"/v"+*latest;
    if(missing(dest)){if(syscall(SYS_renameat2,AT_FDCWD,(t.path+"/candidate").c_str(),AT_FDCWD,dest.c_str(),RENAME_NOREPLACE)||!syncDir(root))return false;}else{auto h=readPrivate(dest+"/sha256",65);if(!h||*h!=hash+'\n'||!slot(root,*latest,scope))return false;}
    if(!slot(root,*latest,scope)||scope.cancelled()||!publishState(root,{*latest,state->active,*latest}))return false;
    return say(receive,"Adapter: activated signed and locally tested rclone v"+*latest+"; previous="+state->active+". Live provider compatibility not established.\n");
}
static bool installUnit(const Str&path,const Str&text){
    auto d=fs::path(path).parent_path().string();if(!ownedDir(d,false))return false;
    if(missing(path)){Temp t(d);if(t.path.empty())return false;const auto staged=t.path+"/unit";if(!create(staged,text)||!syncDir(t.path))return false;if(link(staged.c_str(),path.c_str()))return false;if(unlink(staged.c_str()))return false;return syncDir(d);}
    auto existing=readPrivate(path,4096);return existing&&*existing==text;
}
static bool enabledMarker(const Str&root){auto m=readPrivate(root+"/auto-enabled",16);return m&&*m=="enabled\n";}
static bool enable(const Str&root,const Str&h,const Scope&scope){if(!trusted("/usr/bin/syspulse-native-inspect")||!trusted("/usr/bin/systemctl"))return false;for(auto p:{h+"/.config",h+"/.config/systemd",h+"/.config/systemd/user"}){if(missing(p)&&!makeDir(p))return false;if(!ownedDir(p,false))return false;}
    const auto d=h+"/.config/systemd/user/";const Str service="[Unit]\nDescription=SysPulse signed cloud adapter update\n[Service]\nType=oneshot\nExecStart=/usr/bin/syspulse-native-inspect --cloud-adapter daily\nTimeoutStartSec=12min\nNoNewPrivileges=yes\nUMask=0077\n",timer="[Unit]\nDescription=Daily SysPulse cloud adapter maintenance\n[Timer]\nOnCalendar=daily\nPersistent=true\nRandomizedDelaySec=30min\n[Install]\nWantedBy=timers.target\n";
    if(!installUnit(d+"syspulse-cloud-adapter.service",service)||!installUnit(d+"syspulse-cloud-adapter.timer",timer))return false;
    const auto marker=root+"/auto-enabled";if(missing(marker)&&!create(marker,"enabled\n"))return false;if(!enabledMarker(root)||!syncDir(root))return false;
    if(!command("/usr/bin/systemctl",{"--user","daemon-reload"},scope)||!command("/usr/bin/systemctl",{"--user","enable","--now","syspulse-cloud-adapter.timer"},scope)){unlink(marker.c_str());syncDir(root);return false;}return true;
}
static bool implementation(Args args,const Receive&receive,const Stop&stop,bool browser,const Fetch* fixtureFetch=nullptr,const Str&signers=vendorSigners){Scope scope{stop};if(!ordinary()||scope.cancelled()||args.empty())return false;const auto h=home();if(h.empty()||!trusted("/usr/bin/dpkg"))return false;auto architecture=capture("/usr/bin/dpkg",{"--print-architecture"},environment(false),scope,8,128);if(!architecture||*architecture!="amd64\n")return false;
    const auto root=h+"/.syspulse-cloud-adapter";const bool maintenance=args.front()=="--syspulse-adapter";Str mode=maintenance&&args.size()==2?args[1]:"exec";if(maintenance&&(args.size()!=2||(mode!="status"&&mode!="prepare"&&mode!="update"&&mode!="enable"&&mode!="disable"&&mode!="daily"&&mode!="rollback")))return false;
    if(mode=="exec"&&missing(root))return trusted("/usr/bin/rclone")&&execute("/usr/bin/rclone",args,environment(browser),receive,scope,900,browser);
    if(!makeDir(root))return false;
    Fd held;if(!lock(held,root,mode=="exec"||mode=="status",scope))return false;
    if(mode=="daily"&&missing(root+"/auto-enabled"))return true;
    if(mode=="disable"){const auto p=root+"/auto-enabled";if(missing(p))return say(receive,"Adapter: automatic updates already disabled.\n");if(!enabledMarker(root)||unlink(p.c_str())||!syncDir(root))return false;bool stopped=command("/usr/bin/systemctl",{"--user","disable","--now","syspulse-cloud-adapter.timer"},scope);return say(receive,stopped?"Adapter: automatic updates disabled; existing adapter retained.\n":"Adapter: consent removed; timer stop not verified. Daily invocation remains disabled.\n");}
    auto state=load(root);if(!state)return false;
    if(mode=="exec"){Str exe=state->active=="none"?"/usr/bin/rclone":root+"/v"+state->active+"/rclone";if(state->active=="none"?!trusted(exe):!slot(root,state->active,scope))return false;return execute(exe,args,environment(browser),receive,scope,900,browser);}
    if(mode=="status"){if(state->active=="none"){if(!say(receive,"Adapter: no managed binary; existing distro backend only.\n"))return false;}else if(!slot(root,state->active,scope)||!say(receive,"Adapter: rclone v"+state->active+", previous="+state->previous+", high-water="+state->highest+'\n'))return false;return say(receive,enabledMarker(root)?"Daily update consent: enabled (timer health not checked).\n":"Daily update consent: disabled.\n");}
    if(mode=="rollback"){if(state->previous=="none"||!slot(root,state->previous,scope)||scope.cancelled()||!publishState(root,{state->previous,state->active,state->highest}))return false;return say(receive,"Adapter: rolled back to v"+state->previous+"; newer version will not reactivate automatically.\n");}
    if(mode=="enable"){if(state->active=="none"||!slot(root,state->active,scope)||!enable(root,h,scope))return false;return say(receive,"Adapter: daily signed update timer enabled.\n");}
    if(mode=="prepare"&&state->active!="none")return slot(root,state->active,scope);
    if(mode=="daily"&&!enabledMarker(root))return false;
    Fetch fetch=fixtureFetch?*fixtureFetch:Fetch([&](const Str&url,const Str&dest,std::size_t cap){return download(url,dest,cap,scope);});return update(root,receive,scope,fetch,signers);
}
}
bool available(){return ordinary()&&!home().empty()&&trusted("/usr/bin/dpkg");}
bool invoke(std::vector<std::string> args,const Receive&receive,const Stop&stop,bool browser){try{return implementation(std::move(args),receive,stop,browser);}catch(...){return false;}}
#ifdef SYSPULSE_ADAPTER_FIXTURE
bool fixture(std::vector<std::string> args,const Receive&receive,const Stop&stop,const Str&source,const Str&signer){try{if(!hex(signer,40,true)||!ownedDir(source,false))return false;if(args.size()==2&&args[0]=="fixture-unit")return installUnit(source+"/fixture.timer",args[1]);Fetch fetch=[&](const Str&url,const Str&dest,std::size_t cap){auto name=url.substr(url.find_last_of('/')+1);if(name.empty()||name=="."||name=="..")return false;Fd f(open((source+'/'+name).c_str(),O_RDONLY|O_NONBLOCK|O_NOFOLLOW|O_CLOEXEC));struct stat st{};if(f.n<0||fstat(f.n,&st)||!S_ISREG(st.st_mode)||st.st_uid!=getuid()||st.st_size<=0||static_cast<std::uint64_t>(st.st_size)>cap)return false;Str data(static_cast<std::size_t>(st.st_size),'\0');std::size_t pos=0;while(pos<data.size()){auto n=read(f.n,data.data()+pos,data.size()-pos);if(n<=0)return false;pos+=static_cast<std::size_t>(n);}return create(dest,data);};return implementation(std::move(args),receive,stop,false,&fetch,signer);}catch(...){return false;}}
#endif
}
#else
namespace syspulse::native::adapter {bool available(){return false;}bool invoke(std::vector<std::string>,const Receive&,const Stop&,bool){return false;}}
#endif
