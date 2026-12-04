// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/storage_recovery.hpp"
#include "syspulse/native/ext_summary_recovery.hpp"
#include "syspulse/native/admin_session.hpp"
#include "syspulse/native/archive_admission.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <set>
#include <sstream>
#include <regex>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/sysmacros.h>
#include <sys/wait.h>
#include <unistd.h>
#include <cerrno>
#include <chrono>
#include <thread>
#include <signal.h>
#include <cstring>
#include <linux/landlock.h>
#include <sys/prctl.h>
#include <sys/file.h>
#include <sys/syscall.h>
#include <climits>
#include <pwd.h>
namespace syspulse::native {
namespace fs=std::filesystem;
namespace {
struct Fd { int n; explicit Fd(int v=-1):n(v){} ~Fd(){if(n>=0)close(n);} Fd(const Fd&)=delete; Fd& operator=(const Fd&)=delete; };
std::optional<std::string> readBound(const fs::path& path,std::size_t cap=4096){std::ifstream in(path,std::ios::binary);if(!in)return {};std::string data;std::array<char,4096> b{};while(in){in.read(b.data(),b.size());const auto n=in.gcount();if(n>0)data.append(b.data(),static_cast<std::size_t>(n));if(data.size()>cap)return {};}if(in.bad()||!in.eof()||data.find('\0')!=data.npos)return {};return data;}
bool token(std::string_view s){return !s.empty()&&s.size()<=128&&std::all_of(s.begin(),s.end(),[](unsigned char c){return (c>='0'&&c<='9')||(c>='a'&&c<='z')||(c>='A'&&c<='Z')||c=='-'||c=='_'||c=='.';});}
std::optional<std::string> unescape(std::string_view s){std::string out;for(std::size_t i=0;i<s.size();++i){if(s[i]!='\\'){if(static_cast<unsigned char>(s[i])<32||s[i]==127)return {};out+=s[i];continue;}if(i+3>=s.size())return {};auto esc=s.substr(i+1,3);if(esc=="040")out+=' ';else if(esc=="134")out+='\\';else return {};i+=3;}if(out.empty()||out.front()!='/')return {};return out;}
bool option(std::string_view s,std::string_view wanted){while(!s.empty()){const auto p=s.find(',');if(s.substr(0,p)==wanted)return true;if(p==s.npos)break;s.remove_prefix(p+1);}return false;}
bool ext(std::string_view s){return s=="ext4"||s=="ext3"||s=="ext2";}
bool under(const std::string& path,const std::string& parent){return parent=="/"||path==parent||(path.size()>parent.size()&&path.compare(0,parent.size(),parent)==0&&path[parent.size()]=='/');}
std::string devnum(dev_t d){return std::to_string(major(d))+":"+std::to_string(minor(d));}
std::optional<fs::path> devicePath(const std::string& d){std::error_code ec;auto p=fs::canonical(fs::path("/sys/dev/block")/d,ec);if(ec||!token(p.filename().string()))return {};return p;}
std::optional<std::string> physicalDisk(dev_t dev){auto p=devicePath(devnum(dev));if(!p)return {};std::error_code ec;if(fs::exists(*p/"partition",ec))*p=p->parent_path();if(ec||p->string().find("/virtual/")!=std::string::npos||!fs::exists(*p/"device",ec)||ec||!token(p->filename().string()))return {};auto seq=readBound(*p/"diskseq");if(!seq||!storageCounter(*seq))return {};return p->string()+":"+std::to_string(*storageCounter(*seq));}
std::optional<std::uint64_t> counter(const fs::path& p){auto s=readBound(p);return s?storageCounter(*s):std::nullopt;}
RecoveryInventory liveMounts(){auto m=readBound("/proc/self/mountinfo",262144);return m?parseRecoveryMounts(*m):RecoveryInventory{};}
std::string quoted(const std::string& s){std::ostringstream o;o<<std::quoted(s);return o.str();}
bool validPath(const std::string& s){return s.size()>1&&s.size()<4096&&s.front()=='/'&&std::all_of(s.begin(),s.end(),[](unsigned char c){return c>=32&&c!=127;});}
int openSafe(const std::string& path,bool directory){if(!validPath(path))return -1;Fd f(open("/",O_RDONLY|O_DIRECTORY|O_CLOEXEC));if(f.n<0)return -1;const fs::path p(path);// traversal below owns the relative path
const auto rel=p.relative_path();for(auto it=rel.begin();it!=rel.end();++it){const auto part=it->string();if(part.empty()||part=="."||part=="..")return -1;const bool last=std::next(it)==rel.end();int fd=openat(f.n,part.c_str(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK|((!last||directory)?O_DIRECTORY:0));if(fd<0)return -1;close(f.n);f.n=fd;}const int result=f.n;f.n=-1;return result;}
bool sameFile(const struct stat& a,const struct stat& b){return a.st_dev==b.st_dev&&a.st_ino==b.st_ino&&a.st_size==b.st_size&&a.st_mtim.tv_sec==b.st_mtim.tv_sec&&a.st_mtim.tv_nsec==b.st_mtim.tv_nsec&&a.st_ctim.tv_sec==b.st_ctim.tv_sec&&a.st_ctim.tv_nsec==b.st_ctim.tv_nsec;}
bool noLoop(const struct stat& source){std::error_code ec;unsigned count=0;fs::directory_iterator it("/sys/block",ec),end;if(ec)return false;for(;it!=end;it.increment(ec)){if(ec||++count>8192)return false;auto name=it->path().filename().string();if(name.rfind("loop",0)!=0)continue;auto p=it->path()/"loop"/"backing_file";const bool exists=fs::exists(p,ec);if(ec)return false;if(!exists)continue;auto s=readBound(p);if(!s)return false;if(!s->empty()&&s->back()=='\n')s->pop_back();struct stat v{};if(!validPath(*s)||stat(s->c_str(),&v))return false;if(v.st_dev==source.st_dev&&v.st_ino==source.st_ino)return false;}return !ec;}
bool sourceSafe(int fd,const struct stat& identity){struct stat now{};struct statvfs v{};if(fstat(fd,&now)||!sameFile(now,identity)||fstatvfs(fd,&v)||!(v.f_flag&ST_RDONLY)||!noLoop(identity))return false;auto m=liveMounts();if(!m.complete)return false;bool found=false;for(const auto& r:m.mounts)if(r.device==devnum(identity.st_dev)){found=true;if(!r.readOnly||!r.superReadOnly)return false;}return found;}
bool destinationSafe(int fd,dev_t device,std::uint64_t required){struct stat s{};struct statvfs v{};if(fstat(fd,&s)||s.st_dev!=device||fstatvfs(fd,&v)||(v.f_flag&ST_RDONLY)||!v.f_frsize||v.f_bavail>std::numeric_limits<std::uint64_t>::max()/v.f_frsize||v.f_bavail*v.f_frsize<required)return false;auto p=devicePath(devnum(device));if(!p||counter(fs::path("/sys/fs/ext4")/p->filename()/"errors_count")!=std::optional<std::uint64_t>(0))return false;auto m=liveMounts();if(!m.complete)return false;bool found=false;for(const auto& r:m.mounts)if(r.device==devnum(device)){if(r.type!="ext4"||r.readOnly)return false;found=true;}return found;}
bool readExact(int fd,char* data,std::size_t size){while(size){auto n=read(fd,data,size);if(n<0&&errno==EINTR)continue;if(n<=0)return false;data+=n;size-=static_cast<std::size_t>(n);}return true;}
bool writeExact(int fd,const char* data,std::size_t size){while(size){auto n=write(fd,data,size);if(n<0&&errno==EINTR)continue;if(n<=0)return false;data+=n;size-=static_cast<std::size_t>(n);}return true;}
bool marker(int dir,const char* name,const std::string& value){Fd file(openat(dir,name,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600));return file.n>=0&&writeExact(file.n,value.data(),value.size())&&!fsync(file.n)&&!fsync(dir);}
bool transfer(int a,int b,std::uint64_t size,bool compare){if(lseek(a,0,SEEK_SET)<0||lseek(b,0,SEEK_SET)<0)return false;std::vector<char> x(1024*1024),y(x.size());while(size){auto n=static_cast<std::size_t>(std::min<std::uint64_t>(size,x.size()));if(!readExact(a,x.data(),n))return false;if(compare){if(!readExact(b,y.data(),n)||std::memcmp(x.data(),y.data(),n))return false;}else if(!writeExact(b,x.data(),n))return false;size-=n;}char extra;return read(a,&extra,1)==0&&(!compare||read(b,&extra,1)==0);}
// Check every byte of the working image against the preserved copy plus the
// exact reviewed primary-superblock replacement. No unexpected writes are accepted.
bool compareSummaryCandidate(int backup,int working,std::uint64_t size,const ExtSummaryPlan& plan){
    if(size<2048||plan.state!=ExtSummaryState::mismatch||lseek(backup,0,SEEK_SET)<0||lseek(working,0,SEEK_SET)<0)return false;
    std::vector<char> a(1024*1024),b(a.size());std::uint64_t offset=0;
    while(offset<size){const auto n=static_cast<std::size_t>(std::min<std::uint64_t>(size-offset,a.size()));if(!readExact(backup,a.data(),n)||!readExact(working,b.data(),n))return false;
        if(offset==0){if(n<2048||std::memcmp(a.data()+1024,plan.before.data(),1024))return false;std::memcpy(a.data()+1024,plan.after.data(),1024);}
        if(std::memcmp(a.data(),b.data(),n))return false;
        offset+=n;
    }
    char extra{};return read(backup,&extra,1)==0&&read(working,&extra,1)==0;
}
// Keep the inspected inode pinned across execution. No arbitrary executable or arguments.
bool internalJournalOnly(int fd){std::array<unsigned char,1024> sb{};if(pread(fd,sb.data(),sb.size(),1024)!=static_cast<ssize_t>(sb.size())||sb[56]!=0x53||sb[57]!=0xef)return false;auto le=[&](std::size_t i){return std::uint32_t(sb[i])|(std::uint32_t(sb[i+1])<<8)|(std::uint32_t(sb[i+2])<<16)|(std::uint32_t(sb[i+3])<<24);};return !(le(96)&8)&&le(228)==0&&std::all_of(sb.begin()+208,sb.begin()+224,[](unsigned char c){return c==0;})&&(!(le(92)&4)||le(224)!=0);}
bool restrictFsckWrites(int fd,bool repair){
#if defined(SYS_landlock_create_ruleset) && defined(SYS_landlock_add_rule) && defined(SYS_landlock_restrict_self)
    const long abi=syscall(SYS_landlock_create_ruleset,nullptr,0,LANDLOCK_CREATE_RULESET_VERSION);
    if(abi<3)return false; // truncate handling is required; never silently fall back
    landlock_ruleset_attr rules{};
    rules.handled_access_fs=LANDLOCK_ACCESS_FS_WRITE_FILE|LANDLOCK_ACCESS_FS_REMOVE_DIR|
        LANDLOCK_ACCESS_FS_REMOVE_FILE|LANDLOCK_ACCESS_FS_MAKE_CHAR|LANDLOCK_ACCESS_FS_MAKE_DIR|
        LANDLOCK_ACCESS_FS_MAKE_REG|LANDLOCK_ACCESS_FS_MAKE_SOCK|LANDLOCK_ACCESS_FS_MAKE_FIFO|
        LANDLOCK_ACCESS_FS_MAKE_BLOCK|LANDLOCK_ACCESS_FS_MAKE_SYM|LANDLOCK_ACCESS_FS_REFER|LANDLOCK_ACCESS_FS_TRUNCATE;
#ifdef LANDLOCK_ACCESS_FS_IOCTL_DEV
    if(abi>=5)rules.handled_access_fs|=LANDLOCK_ACCESS_FS_IOCTL_DEV;
#endif
    Fd ruleFd(static_cast<int>(syscall(SYS_landlock_create_ruleset,&rules,sizeof rules,0)));
    if(ruleFd.n<0)return false;
    // e2fsck opens /dev/null for its own output handling. Grant WRITE_FILE
    // only to the verified null device, never its parent or other devices.
    Fd nullPath(open("/dev/null",O_PATH|O_NOFOLLOW|O_CLOEXEC));struct stat nullStat{};
    if(nullPath.n<0||fstat(nullPath.n,&nullStat)||!S_ISCHR(nullStat.st_mode)||major(nullStat.st_rdev)!=1||minor(nullStat.st_rdev)!=3)return false;
    landlock_path_beneath_attr nullRule{};nullRule.parent_fd=nullPath.n;nullRule.allowed_access=LANDLOCK_ACCESS_FS_WRITE_FILE;
    if(syscall(SYS_landlock_add_rule,ruleFd.n,LANDLOCK_RULE_PATH_BENEATH,&nullRule,0))return false;
    if(repair){landlock_path_beneath_attr allowed{};allowed.parent_fd=fd;
        allowed.allowed_access=LANDLOCK_ACCESS_FS_WRITE_FILE|LANDLOCK_ACCESS_FS_TRUNCATE;
        if(syscall(SYS_landlock_add_rule,ruleFd.n,LANDLOCK_RULE_PATH_BENEATH,&allowed,0))return false;
    }
    return prctl(PR_SET_NO_NEW_PRIVS,1,0,0,0)==0&&syscall(SYS_landlock_restrict_self,ruleFd.n,0)==0;
#else
    (void)fd;(void)repair;return false;
#endif
}
// e2fsck may report an unfixed primary free-count mismatch yet exit zero
// (upstream PR_NO_OK). A zero status alone is not clean evidence. Accept only
// the known forced-check transcript; unfamiliar output remains uncertain.
int classifyFsckCheck(int rc,const std::string& output){
    if(rc!=0)return rc;
    if(output.empty()||output.size()>131072||output.back()!='\n'||output.find('\0')!=output.npos)return -1;
    static const std::array<std::string,5> passes={"Pass 1: Checking inodes, blocks, and sizes","Pass 2: Checking directory structure","Pass 3: Checking directory connectivity","Pass 4: Checking reference counts","Pass 5: Checking group summary information"};
    static const std::regex version(R"(^e2fsck [0-9]+\.[0-9]+(\.[0-9]+)? \([^()]+\)$)");
    static const std::regex summary(R"(^/proc/self/fd/9: [0-9]+/[0-9]+ files \([0-9]+(\.[0-9]+)?% non-contiguous\), [0-9]+/[0-9]+ blocks$)");
    static const std::regex mismatch(R"(^Free (blocks|inodes) count wrong \([0-9]+, counted=[0-9]+\)\.$)");
    std::istringstream in(output);std::string line;std::size_t pass=0;bool sawVersion=false,sawSummary=false,dirty=false,pending=false;
    while(std::getline(in,line)){
        if(line.empty())continue;
        if(line.size()>512||std::any_of(line.begin(),line.end(),[](unsigned char c){return c<32||c==127;}))return -1;
        if(sawSummary)return -1;
        if(pending){if(line!="Fix? no")return -1;pending=false;dirty=true;continue;}
        if(!sawVersion&&pass==0&&std::regex_match(line,version)){sawVersion=true;continue;}
        if(pass<passes.size()&&line==passes[pass]){++pass;continue;}
        if(pass==passes.size()&&std::regex_match(line,mismatch)){pending=true;continue;}
        if(pass==passes.size()&&std::regex_match(line,summary)){sawSummary=true;continue;}
        return -1;
    }
    return sawVersion&&sawSummary&&!pending?(dirty?4:0):-1;
}
int fsck(int fd,bool repair){
    if(!internalJournalOnly(fd))return -1;
    const char* exe="/usr/sbin/e2fsck";
    if(!adminTrustedExecutable(exe))return -1;
    const std::string fdPath="/proc/self/fd/"+std::to_string(fd);
    Fd checkFd(open(fdPath.c_str(),(repair?O_RDWR:O_RDONLY)|O_CLOEXEC));
    if(checkFd.n<0)return -1;
    Fd pinned(fcntl(checkFd.n,F_DUPFD_CLOEXEC,10));if(pinned.n<0)return -1;
    int fds[2];if(pipe2(fds,O_CLOEXEC))return -1;
    Fd reader(fds[0]),writer(fds[1]);
    if(fcntl(reader.n,F_SETFL,O_NONBLOCK)<0)return -1;
    const pid_t pid=fork();if(pid<0)return -1;
    if(pid==0){
        if(dup2(writer.n,1)<0||dup2(writer.n,2)<0||dup2(pinned.n,9)<0||fcntl(9,F_SETFD,0)<0)_exit(125);
        int nullfd=open("/dev/null",O_RDONLY|O_CLOEXEC);if(nullfd<0||dup2(nullfd,0)<0||fcntl(0,F_SETFD,0)<0)_exit(125);
#if defined(SYS_close_range)
        if(syscall(SYS_close_range,3u,8u,0u)||syscall(SYS_close_range,10u,UINT_MAX,0u))_exit(125);
#else
        _exit(125);
#endif
        if(!restrictFsckWrites(9,repair))_exit(125);
        char name[]="e2fsck",preen[]="-fp",check[]="-fn",image[]="/proc/self/fd/9";
        char* args[]={name,repair?preen:check,image,nullptr};
        char locale[]="LC_ALL=C",path[]="PATH=/usr/sbin:/usr/bin",config[]="E2FSCK_CONFIG=/dev/null";char* env[]={locale,path,config,nullptr};
        execve(exe,args,env);_exit(125);
    }
    close(writer.n);writer.n=-1;
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::minutes(30);
    std::string output;std::array<char,4096> buf{};int status{};bool done=false,eof=false;
    auto abort=[&](){if(!done){(void)kill(pid,SIGKILL);while(waitpid(pid,&status,0)<0&&errno==EINTR){}}return -1;};
    while(!done||!eof){
        if(std::chrono::steady_clock::now()>=deadline)return abort();
        if(!eof){const auto n=read(reader.n,buf.data(),buf.size());
            if(n>0){if(output.size()+static_cast<std::size_t>(n)>131072)return abort();output.append(buf.data(),static_cast<std::size_t>(n));}
            else if(n==0)eof=true;else if(errno!=EAGAIN&&errno!=EWOULDBLOCK&&errno!=EINTR)return abort();}
        if(!done){const auto w=waitpid(pid,&status,WNOHANG);if(w==pid)done=true;else if(w<0&&errno!=EINTR)return -1;}
        if(done&&eof)break;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    // Retain raw checker evidence, but never certify an incomplete transcript.
    if(!output.empty())(void)writeExact(STDOUT_FILENO,output.data(),output.size());
    if(!WIFEXITED(status)||output.empty()||output.find("ERROR:")!=output.npos||output.find("Permission denied")!=output.npos)return -1;
    const int rc=WEXITSTATUS(status);return repair?rc:classifyFsckCheck(rc,output);
}
}
std::optional<std::uint64_t> storageCounter(std::string_view s){if(!s.empty()&&s.back()=='\n')s.remove_suffix(1);if(s.empty()||s.size()>20)return {};std::uint64_t n{};auto r=std::from_chars(s.data(),s.data()+s.size(),n);if(r.ec!=std::errc{}||r.ptr!=s.data()+s.size())return {};return n;}
RecoveryInventory parseRecoveryMounts(std::string_view input){RecoveryInventory out;if(input.empty()||input.back()!='\n'||input.size()>262144||input.find('\0')!=input.npos)return out;std::istringstream rows{std::string(input)};std::set<std::uint64_t> ids;std::string line;bool root=false;while(std::getline(rows,line)){if(line.size()>8192||out.mounts.size()>=4096)return out;std::istringstream row(line);std::vector<std::string> f;std::string word;while(row>>word)f.push_back(word);if(f.size()<10)return out;const auto id=storageCounter(f[0]);if(!id||!*id||!storageCounter(f[1])||!ids.insert(*id).second)return out;const auto colon=f[2].find(':');if(colon==f[2].npos)return out;const auto majorId=storageCounter(std::string_view(f[2]).substr(0,colon)),minorId=storageCounter(std::string_view(f[2]).substr(colon+1));if(!majorId||!minorId||f[2]!=std::to_string(*majorId)+":"+std::to_string(*minorId))return out;auto sep=std::find(f.begin()+6,f.end(),"-");if(f.end()-sep!=4)return out;auto target=unescape(f[4]);if(!target||!token(*(sep+1))||option(f[5],"ro")==option(f[5],"rw")||option(*(sep+3),"ro")==option(*(sep+3),"rw"))return out;root=root||*target=="/";out.mounts.push_back({f[2],*target,*(sep+1),option(f[5],"ro")||option(*(sep+3),"ro"),option(*(sep+3),"ro")});}out.complete=root&&!out.mounts.empty();return out;}
StorageRecoveryEvidence collectStorageRecovery(){StorageRecoveryEvidence out;auto inv=liveMounts();out.complete=inv.complete;std::set<std::string> seen;for(const auto& row:inv.mounts){if(!ext(row.type)||!seen.insert(row.device).second)continue;if(out.filesystems.size()>=64){out.complete=false;break;}ExtFault f;f.device=row.device;f.target=row.target;f.readOnly=row.readOnly;auto p=devicePath(row.device);if(p){auto name=p->filename();f.device=name.string();auto base=fs::path("/sys/fs/ext4")/name;f.errors=counter(base/"errors_count");f.first=counter(base/"first_error_time");f.last=counter(base/"last_error_time");if(f.device.rfind("loop",0)==0){auto path=readBound(*p/"loop"/"backing_file");if(path){if(!path->empty()&&path->back()=='\n')path->pop_back();if(validPath(*path)){f.backing=*path;std::size_t best=0;for(const auto& host:inv.mounts)if(under(*path,host.target)&&host.target.size()>best){best=host.target.size();f.hostType=host.type;}}}}}if(!f.errors)out.complete=false;out.filesystems.push_back(std::move(f));}return out;}
namespace {
constexpr const char* holdName=".syspulse-storage-hold-v1";
constexpr const char* holdValue="SPSH1\n";
int accountDirectory(uid_t uid){
    if(!uid||getuid()!=geteuid()||getgid()!=getegid()||(getuid()!=0&&getuid()!=uid))return -1;
    struct passwd account{},*pw=nullptr;std::array<char,16384> buffer{};
    if(getpwuid_r(uid,&account,buffer.data(),buffer.size(),&pw)||!pw||!pw->pw_dir)return -1;
    Fd dir(openSafe(pw->pw_dir,true));struct stat st{};
    if(dir.n<0||fstat(dir.n,&st)||st.st_uid!=uid||(st.st_mode&0022))return -1;
    const int result=dir.n;dir.n=-1;return result;
}
bool existingHold(int dir){struct stat st{};return fstatat(dir,holdName,&st,AT_SYMLINK_NOFOLLOW)==0||errno!=ENOENT;}
int holdLock(int dir){
    Fd lock(openat(dir,".syspulse-storage-hold.lock",O_RDWR|O_CREAT|O_NOFOLLOW|O_CLOEXEC,0600));struct stat st{};
    if(lock.n<0||fstat(lock.n,&st)||!S_ISREG(st.st_mode)||st.st_uid!=getuid()||(st.st_mode&0777)!=0600||st.st_nlink!=1||flock(lock.n,LOCK_EX|LOCK_NB))return -1;
    const int result=lock.n;lock.n=-1;return result;
}
bool observedFault(const StorageRecoveryEvidence& e){return std::any_of(e.filesystems.begin(),e.filesystems.end(),[](const auto& f){return f.errors&&*f.errors>0;});}
}
bool storageMutationHold(const StorageRecoveryEvidence& e){return !e.complete||std::any_of(e.filesystems.begin(),e.filesystems.end(),[](const auto& f){return !f.errors||*f.errors>0;});}
bool storagePersistentHoldFor(unsigned uid){if(!uid)return false;Fd dir(accountDirectory(static_cast<uid_t>(uid)));return dir.n<0||existingHold(dir.n);}
bool storagePersistentHold(){return storagePersistentHoldFor(getuid());}
bool storageMaintenanceHold(){
    const auto evidence=collectStorageRecovery();const bool live=storageMutationHold(evidence);
    if(!getuid())return live; // root broker independently rechecks current kernel evidence
    Fd dir(accountDirectory(getuid()));if(dir.n<0)return true;
    if(observedFault(evidence)){
        Fd lock(holdLock(dir.n));if(lock.n<0)return true;
        if(!existingHold(dir.n)){
            // O_EXCL and fsync; any failed/partial marker remains a hold, not an implicit clear.
            Fd file(openat(dir.n,holdName,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600));
            if(file.n>=0){(void)writeExact(file.n,holdValue,std::strlen(holdValue));(void)fsync(file.n);(void)fsync(dir.n);}
        }
    }
    return live||existingHold(dir.n);
}
int clearStorageHold(std::istream& in,std::ostream& out){
    Fd dir(accountDirectory(getuid()));if(dir.n<0){out<<"Refused: private account state unavailable.\n";return 2;}
    if(!existingHold(dir.n)){out<<"No persistent hold recorded. Current evidence remains enforced.\n";return 0;}
    auto fresh=collectStorageRecovery();if(storageMutationHold(fresh)||fresh.filesystems.empty()){out<<"Refused: mounted ext-family counters are unsafe, incomplete or absent.\n";return 2;}
    out<<"Only clear after independently verifying repaired storage or permanently retiring the failed storage. A clean sample alone does not prove recovery. Type RECOVERY VERIFIED: "<<std::flush;
    std::string consent;if(!std::getline(in,consent)||consent!="RECOVERY VERIFIED"){out<<"Cancelled; hold retained.\n";return 1;}
    Fd lock(holdLock(dir.n));fresh=collectStorageRecovery();if(lock.n<0||storageMutationHold(fresh)||fresh.filesystems.empty()){out<<"Refused: state changed or lock unavailable.\n";return 2;}
    Fd file(openat(dir.n,holdName,O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK));struct stat st{};char value[8]{};
    if(file.n<0||fstat(file.n,&st)||!S_ISREG(st.st_mode)||st.st_uid!=getuid()||(st.st_mode&0777)!=0600||st.st_nlink!=1||read(file.n,value,sizeof value)!=static_cast<ssize_t>(std::strlen(holdValue))||std::string_view(value,std::strlen(holdValue))!=holdValue){out<<"Refused: malformed hold state; review locally.\n";return 2;}
    if(unlinkat(dir.n,holdName,0)||fsync(dir.n)){out<<"Clear outcome uncertain; inspect state before retry.\n";return 2;}
    out<<"Owner acknowledged recovery. Persistent hold cleared; live counters still enforced.\n";return 0;
}
std::string storageRecoveryReport(const StorageRecoveryEvidence& e,bool details){std::ostringstream o;o<<"STORAGE RECOVERY SAFETY\n"<<(storageMutationHold(e)?"HOLD: critical filesystem evidence or incomplete coverage; defer cleanup and optimization.\n":"No hold from current mounted ext-family counters (not proof of disk health).\n");unsigned shown=0;for(const auto& f:e.filesystems){if(shown++>=16){o<<"Additional filesystem rows omitted from display.\n";break;}o<<(f.errors&&*f.errors?"CRITICAL: ":"Filesystem: ")<<(details?f.device:"ext-family")<<" errors since check="<<(f.errors?std::to_string(*f.errors):"unknown")<<", "<<(f.readOnly?"read-only":"read-write")<<'\n';if(f.first&&f.last)o<<"First/last error epoch: "<<*f.first<<" / "<<*f.last<<'\n';if(details){o<<"Mount: "<<quoted(f.target)<<'\n';if(!f.backing.empty())o<<"Loop backing: "<<quoted(f.backing)<<"; host type: "<<f.hostType<<'\n';}else if(!f.backing.empty())o<<"Loop image on "<<f.hostType<<" (local paths withheld).\n";}if(!e.complete)o<<"Counter or mount coverage incomplete.\n";if(storageMutationHold(e))o<<"Save work; protect readable data on independent healthy storage. Do not run fsck on a mounted image or force/lazy unmount. Use --storage-preflight for local detail; --storage-recover SOURCE DEST in an offline session with source mounted read-only.\n";return o.str();}
std::string storageRecoveryDelta(const StorageRecoveryEvidence& before,const StorageRecoveryEvidence& after){std::ostringstream o;o<<"STORAGE COUNTER COMPARISON (same live session, not persistent identity)\n";if(!before.complete||!after.complete)o<<"Incomplete coverage: no clean conclusion.\n";for(const auto& old:before.filesystems)if(std::none_of(after.filesystems.begin(),after.filesystems.end(),[&](const auto& f){return old.device==f.device&&old.target==f.target&&old.backing==f.backing;}))o<<"Previous filesystem no longer visible; not proof of repair.\n";for(const auto& current:after.filesystems){auto old=std::find_if(before.filesystems.begin(),before.filesystems.end(),[&](const auto& f){return f.device==current.device&&f.target==current.target&&f.backing==current.backing;});if(old==before.filesystems.end()||!old->errors||!current.errors){o<<"New or unknown counter; re-establish baseline.\n";continue;}if(*current.errors<*old->errors||(old->first&&current.first&&*old->first!=0&&*old->first!=*current.first)){o<<"Counter reset or identity changed; re-establish baseline, not proof of repair.\n";continue;}o<<"Ext-family counter "<<*old->errors<<" -> "<<*current.errors<<"; "<<(*current.errors>*old->errors?"CRITICAL increase":"no increase during sample only")<<'\n';}return o.str();}
std::string storageRecoveryPreflight(){auto e=collectStorageRecovery();std::ostringstream o;o<<storageRecoveryReport(e,true);if(storagePersistentHold())o<<"Persistent account recovery hold active or private state unavailable.\n";unsigned probes=0;for(const auto& f:e.filesystems)if(f.errors&&*f.errors&&validPath(f.target)){if(probes++>=4){o<<"Additional active-user probes omitted.\n";break;}o<<"Mount users (ordinary-user visibility; incomplete is not idle): "<<quoted(f.target)<<'\n';auto users=captureDiagnosticInspection({"/usr/bin/fuser","-vm","--",f.target});o<<(users?users->substr(0,2048):"Unavailable or nonzero result; inspect using fuser -vm locally.\n");if(users&&users->size()>2048)o<<"\nMount-user output capped.\n";}auto inventory=captureDiagnosticInspection({"/usr/bin/lsblk","--bytes","--list","--output","NAME,TYPE,SIZE,FSTYPE,RO,ROTA,MOUNTPOINTS"});o<<"Local storage inventory:\n"<<(inventory?inventory->substr(0,4096):"Unavailable; inspect lsblk locally.\n");if(inventory&&inventory->size()>4096)o<<"\nInventory output capped.\n";o<<"Inspect mount service and SMART on both physical disks before choosing recovery storage. No automatic unmount or repair.\n";auto result=o.str();if(result.size()>16000){result.resize(15800);result+="\nPreflight output capped; missing evidence is not healthy.\n";}return result;}
int recoverImageCopy(const std::string& source,const std::string& destination,std::istream& in,std::ostream& out){
    auto refuse=[&](const char* why){out<<"REFUSED: "<<why<<". Original never intentionally modified; retain any created copies for review.\n";return 2;};
    if(!getuid()||getuid()!=geteuid()||getgid()!=getegid())return refuse("ordinary account required");
    Fd src(openSafe(source,false)),dst(openSafe(destination,true));struct stat s{},d{};
    if(src.n<0||dst.n<0||fstat(src.n,&s)||fstat(dst.n,&d)||!S_ISREG(s.st_mode)||s.st_size<2048||!S_ISDIR(d.st_mode)||d.st_uid!=getuid()||(d.st_mode&0022))return refuse("source must be a regular image and destination a private owned directory");
    const auto a=physicalDisk(s.st_dev),b=physicalDisk(d.st_dev);
    if(!a||!b||a==b)return refuse("independent physical block disks not established");
    const auto size=static_cast<std::uint64_t>(s.st_size);
    auto identities=[&](){return physicalDisk(s.st_dev)==a&&physicalDisk(d.st_dev)==b;};
    if(size>(std::numeric_limits<std::uint64_t>::max()-67108864)/2||!sourceSafe(src.n,s)||!destinationSafe(dst.n,d.st_dev,2*size+67108864))return refuse("source not demonstrably offline/read-only or destination capacity/counter check failed");
    if(!internalJournalOnly(src.n))return refuse("ext image header or internal journal requirements not met");
    const bool fullChecker=adminTrustedExecutable("/usr/sbin/e2fsck");
    // The narrowly scoped native fallback is never a replacement for e2fsck.
    // Do not use it after a checker failure or relax any original-copy safeguards.
    ExtSummaryPlan summary;
    if(!fullChecker){
        struct stat checker{};if(lstat("/usr/sbin/e2fsck",&checker)==0||errno!=ENOENT)return refuse("checker exists but is not trusted or its availability is uncertain");
        summary=inspectExtSummary(src.n);
        if(summary.state!=ExtSummaryState::mismatch){out<<"Full checker unavailable; limited metadata inspection: "<<summary.detail<<'\n';return refuse("no supported summary-only repair candidate");}
        out<<"Full checker unavailable. Candidate correction ONLY: primary free blocks "<<summary.oldBlocks<<" -> "<<summary.newBlocks<<", free inodes "<<summary.oldInodes<<" -> "<<summary.newInodes<<". Full filesystem qualification will remain pending; no replacement/mount or clean-state assertion.\n";
    }
    out<<"Source "<<quoted(source)<<" ("<<size<<" bytes), destination "<<quoted(destination)<<". Separate block disks established by sysfs; SMART health NOT established. Two full copies, one preserved and one working. Confirm live/offline session and independently checked healthy target. Type COPY OFFLINE: "<<std::flush;
    auto exact=[&](std::string_view word){for(char c:word)if(in.get()!=c)return false;return true;};
    if(!exact("COPY OFFLINE\n"))return refuse("copy not authorized");
    if(!identities()||!sourceSafe(src.n,s)||!destinationSafe(dst.n,d.st_dev,2*size+67108864))return refuse("preflight changed");
    const std::string folder="SysPulse-recovery-"+std::to_string(getpid());
    if(mkdirat(dst.n,folder.c_str(),0700))return refuse("new recovery directory unavailable");
    Fd dir(openat(dst.n,folder.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));struct stat ds{};
    if(dir.n<0||fstat(dir.n,&ds)||ds.st_uid!=getuid()||(ds.st_mode&0777)!=0700||ds.st_dev!=d.st_dev||fsync(dst.n))return refuse("private recovery directory not durable");
    out<<"Recovery directory: "<<quoted(destination+"/"+folder)<<'\n';
    Fd backup(openat(dir.n,"original-copy.img",O_RDWR|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600));
    if(backup.n<0||!transfer(src.n,backup.n,size,false)||fsync(backup.n)||!transfer(src.n,backup.n,size,true)||!sourceSafe(src.n,s)||fchmod(backup.n,0400)||fsync(backup.n)||fsync(dir.n))return refuse("backup copy not independently verified and durable");
    if(!marker(dir.n,"backup.verified","Original preserved copy compared byte-for-byte with read-only source.\n"))return refuse("backup verification marker unavailable");
    out<<"Original copy verified byte-for-byte and synced; retained read-only.\n";
    Fd work(openat(dir.n,"working-copy.img",O_RDWR|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600));
    if(work.n<0||!transfer(backup.n,work.n,size,false)||fsync(work.n)||!transfer(backup.n,work.n,size,true)||fsync(dir.n))return refuse("working copy not verified");
    struct stat w{};if(fstat(work.n,&w)||!noLoop(w))return refuse("working image attached or state unknown");
    if(!fullChecker){
        const auto reviewed=inspectExtSummary(work.n);
        if(reviewed.state!=ExtSummaryState::mismatch||reviewed.before!=summary.before||reviewed.after!=summary.after)return refuse("summary candidate changed during copy");
        out<<"Type REPAIR SUMMARY COPY to authorize one primary superblock summary correction on the working copy only. Full checker is still required: "<<std::flush;
        if(!exact("REPAIR SUMMARY COPY\n"))return refuse("limited repair not authorized");
        if(!identities()||!sourceSafe(src.n,s)||!destinationSafe(dst.n,d.st_dev,0)||fstat(work.n,&w)||!noLoop(w)||!transfer(src.n,backup.n,size,true)||!transfer(backup.n,work.n,size,true))return refuse("summary repair revalidation failed");
        if(!marker(dir.n,"summary.intent","Authorized limited primary summary correction. Outcome unknown until independently checked.\n"))return refuse("durable summary intent unavailable");
        if(!repairExtSummaryCopy(work.n,reviewed)||fsync(dir.n)||fstat(work.n,&w)||!noLoop(w)||!identities()||!destinationSafe(dst.n,d.st_dev,0)||!transfer(src.n,backup.n,size,true)||!compareSummaryCandidate(backup.n,work.n,size,reviewed)||!sourceSafe(src.n,s))return refuse("summary repair uncertain; preserve copies, never automatically replay");
        if(!marker(dir.n,"summary.candidate","Primary summary now agrees with verified group metadata. Full e2fsck and file-content validation REQUIRED. NOT certified; do not replace original.\n"))return refuse("durable candidate marker unavailable");
        out<<"LIMITED CORRECTION VERIFIED: primary superblock summary only. Filesystem NOT qualified; full offline e2fsck and file-content checks required. Original preserved.\n";
        return 3; // explicitly incomplete, never normal repair-success exit
    }
    const int before=fsck(work.n,false);out<<"Read-only working-copy e2fsck exit: "<<before<<'\n';
    if(before==0){
        if(!identities()||!sourceSafe(src.n,s)||!destinationSafe(dst.n,d.st_dev,0)||fstat(work.n,&w)||!noLoop(w)||!transfer(src.n,backup.n,size,true)||!transfer(backup.n,work.n,size,true))return refuse("clean-check revalidation failed");
        if(!marker(dir.n,"check.verified","Forced read-only check returned zero; no repair attempted.\n"))return refuse("check verification marker unavailable");
        out<<"No inconsistencies reported in offline check; no repair run. Inspect recovered files independently.\n";return 0;
    }
    if(before!=4)return refuse("unexpected or operational fsck result; manual expert review needed");
    out<<"Type REPAIR COPY to authorize e2fsck -fp on working-copy only (safe preen may refuse complex damage): "<<std::flush;
    if(!exact("REPAIR COPY\n"))return refuse("repair not authorized");
    if(!identities()||!sourceSafe(src.n,s)||!destinationSafe(dst.n,d.st_dev,0)||fstat(work.n,&w)||!noLoop(w)||!transfer(src.n,backup.n,size,true)||!transfer(backup.n,work.n,size,true))return refuse("revalidation failed");
    if(!marker(dir.n,"repair.intent","Verified independent preserved copy and working copy. Authorized safe preen; outcome unknown until verified.\n"))return refuse("durable repair intent unavailable");
    const int repair=fsck(work.n,true);out<<"Repair exit: "<<repair<<'\n';
    if(fsync(work.n)||fsync(dir.n)||(repair!=0&&repair!=1))return refuse("repair incomplete/uncertain; retain original and backup; never replay automatically");
    if(fstat(work.n,&w)||!noLoop(w))return refuse("working image attachment changed after repair");
    const int after=fsck(work.n,false);out<<"Post-repair forced read-only check exit: "<<after<<'\n';
    if(after||fstat(work.n,&w)||!noLoop(w)||!identities()||!destinationSafe(dst.n,d.st_dev,0)||!transfer(src.n,backup.n,size,true)||!sourceSafe(src.n,s))return refuse("post-check or original-copy verification failed");
    if(!marker(dir.n,"repair.verified","Forced offline e2fsck read-only exit 0; original preserved copy still byte-identical. File contents and owner acceptance pending.\n"))return refuse("durable verification marker unavailable");
    out<<"Working copy passed forced filesystem check. File contents and actual application behavior still require independent verification. Never automatically replace or mount original.\n";
    return 0;
}
#ifdef SYSPULSE_STORAGE_FIXTURE
int storageFixtureClassifyFsck(int rc,const std::string& output){return classifyFsckCheck(rc,output);}
bool storageFixtureTransfer(int a,int b,std::uint64_t size,bool compare){return transfer(a,b,size,compare);}
int storageFixtureFsck(int fd,bool repair){return fsck(fd,repair);}
bool storageFixtureInternalJournal(int fd){return internalJournalOnly(fd);}
bool storageFixtureRestrict(int fd,bool repair){return restrictFsckWrites(fd,repair);}
bool storageFixtureCompareSummary(int a,int b,std::uint64_t n,const ExtSummaryPlan& p){return compareSummaryCandidate(a,b,n,p);}
#endif
}
