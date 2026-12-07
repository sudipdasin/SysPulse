// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/archive_admission.hpp"
#include "syspulse/native/admin_session.hpp"
#include "syspulse/native/autonomous_repair.hpp"
#include "syspulse/native/intelligent_diagnosis.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include "syspulse/native/online_cooldown.hpp"
#include "sealed_request.hpp"
#include "local_socket_policy.hpp"
#include "evidence_file.hpp"
#include <optional>
#include <fstream>
#include <charconv>
#include <sstream>
#include <set>
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/prctl.h>
#include "syspulse/native/smart_live.hpp"
namespace syspulse::native {
namespace {
bool zeros(std::string_view s){return std::all_of(s.begin(),s.end(),[](char c){return c==0;});}
std::optional<std::size_t> octal(std::string_view s){
    while(!s.empty()&&s.front()==' ')s.remove_prefix(1);
    std::size_t n=0,i=0;for(;i<s.size()&&s[i]>='0'&&s[i]<='7';++i){if(n>(SIZE_MAX-7)/8)return {};n=n*8+static_cast<unsigned>(s[i]-'0');}
    if(!i||!std::all_of(s.begin()+static_cast<std::ptrdiff_t>(i),s.end(),[](char c){return c==0||c==' ';}))return {};
    return n;
}
std::optional<std::string> name(std::string_view s){auto end=s.find('\0');if(end==s.npos||!zeros(s.substr(end)))return {};return std::string(s.substr(0,end));}
}
bool validateNativeTar(std::string_view tar,const ArchiveLayout& expected,std::size_t limit){
    if(tar.size()>limit||tar.size()<1024||tar.size()%512||expected.empty())return false;
    std::set<std::string> seen;bool ended=false;
    while(tar.size()>=512){
        const auto h=tar.substr(0,512);if(zeros(h)){ended=tar.size()>=1024&&zeros(tar);break;}
        auto path=name(h.substr(0,100));auto mode=octal(h.substr(100,8));auto uid=octal(h.substr(108,8)),gid=octal(h.substr(116,8)),size=octal(h.substr(124,12)),checksum=octal(h.substr(148,8));
        if(!path||!mode||!uid||!gid||!size||!checksum||*uid||*gid||!zeros(h.substr(157,100)))return false;
        // Reject PAX/GNU extension records, prefix paths, sparse files and noncanonical headers.
        if(h.substr(257,8)!=std::string_view("ustar  \0",8)&&h.substr(257,8)!=std::string_view("ustar\00000",8))return false;
        if(!zeros(h.substr(345,155)))return false;
        std::size_t sum=0;for(std::size_t i=0;i<512;++i)sum+=i>=148&&i<156?32:static_cast<unsigned char>(h[i]);if(sum!=*checksum)return false;
        const auto it=expected.find(*path);if(it==expected.end()||!seen.insert(*path).second)return false;
        const auto& rule=it->second;if(*mode!=rule.mode||*size>rule.maxBytes)return false;
        if(rule.directory?(h[156]!='5'||*size):(h[156]!='0'||!*size))return false;
        if(*size>tar.size()-512)return false;
        const auto padding=(512-*size%512)%512;if(padding>tar.size()-512-*size||!zeros(tar.substr(512+*size,padding)))return false;
        tar.remove_prefix(512+*size+padding);
    }
    if(!ended)return false;
    for(const auto& entry:expected)if(entry.second.required&&!seen.count(entry.first))return false;
    return true;
}
namespace {
struct CaptureLimits {std::size_t bytes; rlim_t memory,cpu; std::chrono::milliseconds wall; rlim_t fileBytes{64u*1024u*1024u};bool localSocketsOnly{false};bool allowPrivateSocketpair{false};};
enum class CaptureStatus { Success, Setup, Overflow, Timeout, ChildFailure, IoFailure };
struct CaptureResult {CaptureStatus status; std::string bytes; int childStatus{};};
// Internal bounded capture for trusted read-only commands. Never use for package
// mutations. The fault adapter is compiled only into a separate test executable.
CaptureResult capture(char* const argv[],const CaptureLimits& limits,bool allowNonzero=false,char* const* sessionEnv=nullptr,int inputFd=-1,int workspaceFd=-1){
    char envPath[]="PATH=/usr/bin:/usr/sbin:/bin:/sbin",lang[]="LC_ALL=C",home[]="HOME=/nonexistent";char* env[]={envPath,lang,home,nullptr};
    int pipefd[2];if(pipe2(pipefd,O_CLOEXEC))return {CaptureStatus::Setup,{}};
    // Normalize pipe descriptors even when a caller has closed stdin/stdout/stderr.
    int fds[]={fcntl(pipefd[0],F_DUPFD_CLOEXEC,3),fcntl(pipefd[1],F_DUPFD_CLOEXEC,3)};
    close(pipefd[0]);close(pipefd[1]);
    if(fds[0]<0||fds[1]<0){for(int fd:fds)if(fd>=0)close(fd);return {CaptureStatus::Setup,{}};}
    // Allocate before fork; allocation failure cannot strand a child.
    std::string bytes;try{bytes.reserve(limits.bytes);}catch(...){close(fds[0]);close(fds[1]);return {CaptureStatus::Setup,{}};}
    const auto child=fork();if(child<0){close(fds[0]);close(fds[1]);return {CaptureStatus::Setup,{}};}
    if(child==0){
        const rlimit memory{limits.memory,limits.memory},cpu{limits.cpu,limits.cpu},core{0,0},file{limits.fileBytes,limits.fileBytes};
        if((allowNonzero&&prctl(PR_SET_NO_NEW_PRIVS,1,0,0,0))||setpgid(0,0)||setrlimit(RLIMIT_AS,&memory)||setrlimit(RLIMIT_CPU,&cpu)||setrlimit(RLIMIT_CORE,&core)||setrlimit(RLIMIT_FSIZE,&file))_exit(126);
        if(workspaceFd>=0){if(fchdir(workspaceFd))_exit(126);umask(0077);}
        const int null=open("/dev/null",O_RDWR|O_CLOEXEC);if(null<0||dup2(null,2)<0||dup2(inputFd>=0?inputFd:null,0)<0||dup2(fds[1],1)<0)_exit(126);
        // dup2 is a no-op when null == 0 or 2; remove inherited CLOEXEC explicitly.
        if(fcntl(0,F_SETFD,0)||fcntl(1,F_SETFD,0)||fcntl(2,F_SETFD,0)||close_range(3,~0u,0))_exit(126);
        if(limits.localSocketsOnly&&!restrictLocalToolSockets(limits.allowPrivateSocketpair))_exit(126);
        execve(argv[0],argv,sessionEnv?sessionEnv:env);_exit(127);
    }
    close(fds[1]);(void)setpgid(child,child);
    const auto end=std::chrono::steady_clock::now()+limits.wall;
    auto state=fcntl(fds[0],F_SETFL,O_NONBLOCK)==0?CaptureStatus::Success:CaptureStatus::IoFailure;
    bool eof=false;std::array<char,16384> buffer{};
    while(state==CaptureStatus::Success&&!eof){
        const auto remaining=std::chrono::duration_cast<std::chrono::milliseconds>(end-std::chrono::steady_clock::now()).count();
        if(remaining<=0){state=CaptureStatus::Timeout;break;}
        pollfd p{fds[0],POLLIN,0};const int ready=poll(&p,1,static_cast<int>(std::min<long long>(remaining,100)));
        if(ready<0){if(errno==EINTR)continue;state=CaptureStatus::IoFailure;break;}if(!ready)continue;
        const auto n=read(fds[0],buffer.data(),buffer.size());if(n<0){if(errno==EINTR||errno==EAGAIN)continue;state=CaptureStatus::IoFailure;break;}if(!n){eof=true;break;}
        if(static_cast<std::size_t>(n)>limits.bytes-bytes.size()){state=CaptureStatus::Overflow;break;}bytes.append(buffer.data(),static_cast<std::size_t>(n));
    }
    close(fds[0]);int status{};
    // Observe without reaping: retain the leader PID until its process group
    // has been cleaned up, including descendants that closed their output.
    siginfo_t info{};bool exited=false;
    auto observe=[&]{for(;;){info={};if(waitid(P_PID,static_cast<id_t>(child),&info,WEXITED|WNOHANG|WNOWAIT)==0){exited=info.si_pid==child;return true;}if(errno!=EINTR)return false;}};
    if(state==CaptureStatus::Success&&eof){
        while(std::chrono::steady_clock::now()<end){if(!observe())return {CaptureStatus::IoFailure,{}};if(exited)break;poll(nullptr,0,5);}
        if(!exited)state=CaptureStatus::Timeout;
    }
    // If the child is no longer ours, do not signal a potentially reused PID.
    if(!observe())return {CaptureStatus::IoFailure,{}};
    kill(-child,SIGKILL);if(!exited)kill(child,SIGKILL);
    pid_t waited;do{waited=waitpid(child,&status,0);}while(waited<0&&errno==EINTR);
    if(waited!=child)return {CaptureStatus::IoFailure,{}};
    if(state!=CaptureStatus::Success)return {state,{},status};
    if(!WIFEXITED(status)||(!allowNonzero&&WEXITSTATUS(status)!=0))return {CaptureStatus::ChildFailure,{},status};
    return {CaptureStatus::Success,std::move(bytes),status};
}
}
bool preflightNativeTar(const std::filesystem::path& path,bool control,const ArchiveLayout& expected){
    constexpr std::size_t payloadLimit=32u*1024u*1024u,controlLimit=256u*1024u;
    const auto limit=control?controlLimit:payloadLimit;
    if(!adminTrustedExecutable("/usr/bin/dpkg-deb"))return false;
    auto filename=path.string();char executable[]="/usr/bin/dpkg-deb",ctrl[]="--ctrl-tarfile",data[]="--fsys-tarfile";
    char* argv[]={executable,control?ctrl:data,filename.data(),nullptr};
    auto result=capture(argv,{limit,384u*1024u*1024u,15,std::chrono::seconds(20)});
    return result.status==CaptureStatus::Success&&validateNativeTar(result.bytes,expected,limit);
}
// Caller supplies only internal, typed, read-only updater commands. Output from
// curl/gpgv redirected to private files is also subject to RLIMIT_FSIZE.
std::optional<std::string> captureUpdateInspection(std::vector<std::string> args,unsigned seconds){
    if(args.empty()||seconds<1||seconds>35||!adminTrustedExecutable(args.front()))return {};
    std::vector<char*> argv;for(auto& a:args){if(a.find('\0')!=a.npos)return {};argv.push_back(a.data());}argv.push_back(nullptr);
    auto result=capture(argv.data(),{256u*1024u,768u*1024u*1024u,25,std::chrono::seconds(seconds)});
    if(result.status!=CaptureStatus::Success)return {};
    return std::move(result.bytes);
}
// Internal fixed read-only diagnostic routes; ordinary-user session only.
static std::optional<std::string> captureDiagnosticCommand(std::vector<std::string> args,bool session,unsigned seconds=4,int inputFd=-1,int* exitCode=nullptr){
    if(exitCode)*exitCode=-1;
    if(args.empty()||!getuid()||getuid()!=geteuid()||getgid()!=getegid()||!adminTrustedExecutable(args.front()))return {};
    std::vector<char*> argv;for(auto& a:args){if(a.find('\0')!=a.npos)return {};argv.push_back(a.data());}argv.push_back(nullptr);
    std::vector<std::string> environment{"PATH=/usr/bin:/usr/sbin:/bin:/sbin","LC_ALL=C","SYSTEMD_COLORS=0","SYSTEMD_PAGER=cat"};
    if(session){for(const char* key:{"HOME","DISPLAY","XAUTHORITY","DBUS_SESSION_BUS_ADDRESS","XDG_RUNTIME_DIR","XDG_CONFIG_HOME","XDG_CONFIG_DIRS"})if(const auto* value=std::getenv(key);value&&std::char_traits<char>::length(value)<=4096)environment.emplace_back(std::string(key)+"="+value);}
    else environment.emplace_back("HOME=/nonexistent");
    std::vector<char*> env;for(auto& e:environment)env.push_back(e.data());env.push_back(nullptr);
    auto result=capture(argv.data(),{256u*1024u,384u*1024u*1024u,seconds<=4?3u:10u,std::chrono::seconds(seconds)},true,env.data(),inputFd);
    if(exitCode){if(result.status==CaptureStatus::Timeout)*exitCode=-2;else if(result.status==CaptureStatus::Overflow)*exitCode=-3;else if(result.status==CaptureStatus::Success&&WIFEXITED(result.childStatus))*exitCode=WEXITSTATUS(result.childStatus);}
    if(result.status!=CaptureStatus::Success||!WIFEXITED(result.childStatus)||WEXITSTATUS(result.childStatus)!=0)return {};
    return std::move(result.bytes);
}
std::optional<std::string> captureDiagnosticInspection(std::vector<std::string> args,bool session){return captureDiagnosticCommand(std::move(args),session);}
namespace {
constexpr const char* localLlama="/usr/bin/llama-cli";
constexpr const char* localGguf="/usr/share/syspulse-native-preview/models/qwen3-0.6b-q4.gguf";
constexpr std::uint64_t localHeadroom=2ull*1024*1024*1024;
bool localModelFile(){
    struct stat s{};for(const char* d:{"/","/usr","/usr/share","/usr/share/syspulse-native-preview","/usr/share/syspulse-native-preview/models"})
        if(lstat(d,&s)||!S_ISDIR(s.st_mode)||s.st_uid!=0||(s.st_mode&0022))return false;
    const int fd=open(localGguf,O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK);if(fd<0)return false;
    char magic[4]{};const bool ok=fstat(fd,&s)==0&&S_ISREG(s.st_mode)&&s.st_uid==0&&s.st_nlink==1&&!(s.st_mode&0022)&&s.st_size>=64*1024*1024&&s.st_size<=768ll*1024*1024&&read(fd,magic,4)==4&&std::string_view(magic,4)=="GGUF";close(fd);return ok;
}
std::optional<std::uint64_t> localNumber(std::string_view s){std::uint64_t n{};auto p=std::from_chars(s.data(),s.data()+s.size(),n);if(p.ec!=std::errc{}||p.ptr!=s.data()+s.size())return {};return n;}
bool localMemoryHeadroom(){
    std::ifstream m("/proc/meminfo");std::string row;bool enough=false;
    while(std::getline(m,row)){if(row.rfind("MemAvailable:",0)==0){std::istringstream in(row.substr(13));std::uint64_t kb{};std::string unit;if(in>>kb>>unit)enough=unit=="kB"&&kb>=localHeadroom/1024;break;}}
    if(!enough)return false;
    // Respect a cgroup-v2 limit, including every ancestor; unknown finite usage fails closed.
    std::ifstream cg("/proc/self/cgroup");std::string group;
    while(std::getline(cg,row))if(row.rfind("0::/",0)==0){group=row.substr(3);break;}
    if(group.empty())return false;
    std::filesystem::path rel(group);for(auto& component:rel)if(component==".."||component==".")return false;
    const std::filesystem::path base("/sys/fs/cgroup");auto path=base/rel.relative_path();
    for(unsigned depth=0;depth<128;++depth){std::ifstream max(path/"memory.max");std::string limit;
        if(!(max>>limit))return false;
        if(limit!="max"){auto cap=localNumber(limit);std::ifstream usedFile(path/"memory.current");std::string used; if(!(usedFile>>used))return false;auto cur=localNumber(used);if(!cap||!cur||*cur>*cap||*cap-*cur<localHeadroom)return false;}
        if(path==base)return true;
        auto parent=path.parent_path();if(parent==path)return false;path=parent;
    }return false;
}
}
std::string localModelReadiness(){
    if(!getuid()||getuid()!=geteuid()||getgid()!=getegid())return "ordinary desktop account required";
    if(!adminTrustedExecutable(localLlama))return "trusted llama.cpp executable not installed";
    if(!localModelFile())return "administrator-provisioned compact GGUF model missing or inadmissible";
    if(!localMemoryHeadroom())return "insufficient verified memory headroom (2 GiB required)";
    return "eligible for experimental local inference";
}
std::optional<std::string> captureLocalPriorityReview(std::string_view prompt){
    if(prompt.empty()||prompt.size()>2048||prompt.find('\0')!=prompt.npos||localModelReadiness()!="eligible for experimental local inference")return {};
    // Fixed trusted local executable, model and options. Socket creation and io_uring blocked;
    // no network, inherited credentials or raw machine logs. Process group reaped on exit.
    const std::string grammar=R"(root ::= "{" ws "\"order\"" ws ":" ws "[" ws ([0-6] (ws "," ws [0-6])*)? ws "]" ws "}" ws
ws ::= [ \t\r\n]*)";
    std::vector<std::string> args{localLlama,"-m",localGguf,"-p",std::string(prompt),"--no-conversation","--no-display-prompt","--simple-io","--no-warmup","-ngl","0","-t","1","-tb","1","-c","1024","-n","64","--temp","0","--grammar",grammar};
    std::vector<char*> argv;for(auto& a:args)argv.push_back(a.data());argv.push_back(nullptr);
    auto r=capture(argv.data(),{4096,static_cast<rlim_t>(1536ull*1024*1024),25,std::chrono::seconds(45),0,true},true);
    if(r.status!=CaptureStatus::Success||!WIFEXITED(r.childStatus)||WEXITSTATUS(r.childStatus)!=0)return {};
    return std::move(r.bytes);
}
namespace {
// Pin the working directory before spawning; child-created files remain private.
// This is not a filesystem sandbox: trusted tools still receive absolute paths.
struct ToolWorkspace {
    evidence_file::Fd fd;
    struct stat initial{};
    std::optional<std::uint64_t> mount;
    explicit ToolWorkspace(const std::string& path):fd(evidence_file::openPath(path,true)) {
        if(fd.n<0||fstat(fd.n,&initial)||!S_ISDIR(initial.st_mode)||initial.st_uid!=getuid()||(initial.st_mode&07077)||!evidence_file::evidenceFilesystem(fd.n))return;
        mount=evidence_file::mountIdentity(fd.n);
    }
    bool current(const std::string& path)const {
        if(!mount)return false;
        auto named=evidence_file::openPath(path,true);struct stat st{};
        return named.n>=0&&!fstat(named.n,&st)&&S_ISDIR(st.st_mode)&&st.st_uid==getuid()&&!(st.st_mode&07077)&&initial.st_dev==st.st_dev&&initial.st_ino==st.st_ino&&evidence_file::mountIdentity(named.n)==mount;
    }
};
bool fixtureTool(std::string_view path){
    constexpr std::string_view allowed[]={"/usr/bin/restic","/usr/bin/ddrescue","/usr/sbin/mke2fs","/usr/sbin/partclone.ext4","/usr/sbin/partclone.chkimg","/usr/sbin/debugfs","/usr/sbin/e2fsck","/usr/bin/rsync","/usr/bin/rclone"};
    return std::find(std::begin(allowed),std::end(allowed),path)!=std::end(allowed);
}
}
// Private disposable-data qualification, not an administrator or user-data runner.
std::optional<std::string> captureTechnologyFixture(std::vector<std::string> args,const std::string& workspace){
    if(args.empty()||!fixtureTool(args.front())||!getuid()||getuid()!=geteuid()||getgid()!=getegid()||!adminTrustedExecutable(args.front()))return {};
    if(workspace.rfind("/tmp/syspulse-tool-fixture-",0)!=0||workspace.find('/',5)!=std::string::npos)return {};
    ToolWorkspace pinned(workspace);if(!pinned.current(workspace))return {};
    std::vector<char*> argv;for(auto& a:args){if(a.find('\0')!=a.npos)return {};argv.push_back(a.data());}argv.push_back(nullptr);
    std::vector<std::string> environment{"PATH=/usr/bin:/usr/sbin:/bin:/sbin","LC_ALL=C","HOME="+workspace,"TMPDIR="+workspace,"XDG_CACHE_HOME="+workspace+"/cache","GOMAXPROCS=2","GOMEMLIMIT=128MiB"};
    std::vector<char*> env;for(auto& e:environment)env.push_back(e.data());env.push_back(nullptr);
    auto result=capture(argv.data(),{256u*1024u,static_cast<rlim_t>(3ull*1024*1024*1024),15,std::chrono::seconds(25),64u*1024u*1024u,true,true},true,env.data(),-1,pinned.fd.n);
    if(!pinned.current(workspace)||result.status!=CaptureStatus::Success||!WIFEXITED(result.childStatus)||WEXITSTATUS(result.childStatus)!=0)return {};
    return std::move(result.bytes);
}
// Bounded local Restic and regular-file recovery pilot; no general command or environment input.
std::optional<std::string> captureTechnologyLocal(std::vector<std::string> args,const std::string& workspace){
    if(args.empty()||(args.front()!="/usr/bin/restic"&&args.front()!="/usr/bin/ddrescue"&&args.front()!="/usr/sbin/partclone.ext4"&&args.front()!="/usr/sbin/partclone.chkimg"&&args.front()!="/usr/sbin/e2fsck"&&args.front()!="/usr/sbin/lynis")||!getuid()||getuid()!=geteuid()||getgid()!=getegid()||!adminTrustedExecutable(args.front()))return {};
    ToolWorkspace pinned(workspace);if(!pinned.current(workspace))return {};
    std::vector<char*> argv;for(auto& a:args){if(a.find('\0')!=a.npos)return {};argv.push_back(a.data());}argv.push_back(nullptr);
    std::vector<std::string> environment{"PATH=/usr/bin:/usr/sbin:/bin:/sbin","LC_ALL=C",args.front()=="/usr/sbin/lynis"?"HOME="+workspace:"HOME=/nonexistent","TMPDIR="+workspace,"GOMAXPROCS=2","GOMEMLIMIT=128MiB"};
    std::vector<char*> env;for(auto& e:environment)env.push_back(e.data());env.push_back(nullptr);
    const bool lynis=args.front()=="/usr/sbin/lynis";
    auto result=capture(argv.data(),{256u*1024u,static_cast<rlim_t>(3ull*1024*1024*1024),45,std::chrono::seconds(90),64u*1024u*1024u,true},true,env.data(),-1,pinned.fd.n);
    if(!pinned.current(workspace)||result.status!=CaptureStatus::Success||!WIFEXITED(result.childStatus)||(WEXITSTATUS(result.childStatus)!=0&&!(lynis&&WEXITSTATUS(result.childStatus)==78)))return {};
    return std::move(result.bytes);
}
// Fixed, bounded NSS lookup. Failure is not proof of a DNS root cause.
DnsProbe probeDnsHost(std::string_view host){
 if(!validDnsHost(host)||getuid()!=geteuid()||getgid()!=getegid()||!adminTrustedExecutable("/usr/bin/getent"))return DnsProbe::Unknown;
 std::string name=std::string(host)+".";char exe[]="/usr/bin/getent",db[]="ahosts";char* argv[]={exe,db,name.data(),nullptr};
 auto r=capture(argv,{16384,384u*1024u*1024u,3,std::chrono::seconds(6)},true);
 if(r.status!=CaptureStatus::Success||!WIFEXITED(r.childStatus))return DnsProbe::Unknown;
 if(WEXITSTATUS(r.childStatus)==2&&r.bytes.empty())return DnsProbe::Failed;
 if(WEXITSTATUS(r.childStatus)!=0||r.bytes.empty()||r.bytes.back()!='\n')return DnsProbe::Unknown;
 std::string_view rows=r.bytes;unsigned count=0;
 while(!rows.empty()){auto end=rows.find('\n');auto line=rows.substr(0,end);rows.remove_prefix(end+1);auto split=line.find_first_of(" \t");if(split==line.npos||split>INET6_ADDRSTRLEN||++count>256)return DnsProbe::Unknown;std::string addr(line.substr(0,split));std::array<unsigned char,16> parsed{};if(inet_pton(AF_INET,addr.c_str(),parsed.data())!=1&&inet_pton(AF_INET6,addr.c_str(),parsed.data())!=1)return DnsProbe::Unknown;}
 return count?DnsProbe::Resolved:DnsProbe::Unknown;
}
// Only the three existing XFCE integer properties; no creation, reset, root or shell.
bool capturePointerSettingWrite(unsigned slot,int value){
    constexpr const char* properties[]={"/Net/DoubleClickTime","/Net/DoubleClickDistance","/Net/DndDragThreshold"};
    if(slot>=3||value<0||value>999999999)return false;
    return captureDiagnosticCommand({"/usr/bin/xfconf-query","-c","xsettings","-p",properties[slot],"-s",std::to_string(value)},true).has_value();
}
// Fixed ordinary-user start only. A timeout does not cancel a manager-owned job.
bool captureAudioServiceStart(unsigned slot){
    auto unit=audioRepairUnit(slot);if(!unit||repairServiceSystem(slot))return false;
    return captureDiagnosticCommand({"/usr/bin/systemctl","--user","--no-pager","--no-ask-password","--job-mode=fail","start",unit},true,15).has_value();
}
bool captureKeyboardSettingWrite(unsigned slot,bool value){
    constexpr const char* keys[]={"/SlowKeys","/BounceKeys","/StickyKeys"};
    if(slot==3)return captureDiagnosticCommand({"/usr/bin/xfconf-query","-c","xfwm4","-p","/general/use_compositing","-s",value?"true":"false"},true).has_value();
    if(slot>=3)return false;
    return captureDiagnosticCommand({"/usr/bin/xfconf-query","-c","accessibility","-p",keys[slot],"-s",value?"true":"false"},true).has_value();
}
bool captureThemeSettingWrite(const std::string& name){
    if(name.empty()||name.size()>64||name.front()=='-'||!std::all_of(name.begin(),name.end(),[](unsigned char c){return (c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-'||c=='_';}))return false;
    return captureDiagnosticCommand({"/usr/bin/xfconf-query","-c","xsettings","-p","/Net/ThemeName","-s",name},true).has_value();
}
// curl --fail rejects HTTP 4xx/5xx but does not reject all 3xx responses.
// A trusted curl appends exactly one status frame. Never interpret an HTTP
// error or redirect body as successful model/research evidence.
std::optional<std::string> admitOnlineHttp200(std::string_view output,std::size_t bodyLimit){
    constexpr std::string_view suffix="\n200";
    if(output.size()<=suffix.size()||output.substr(output.size()-suffix.size())!=suffix)return {};
    output.remove_suffix(suffix.size());
    if(output.size()>bodyLimit||output.find('\0')!=output.npos)return {};
    return std::string(output);
}
bool isGatewayQuotaFrame(std::string_view output){return output=="{\"error\":\"quota-limit\"}\n429";}
bool isProviderQuotaFrame(std::string_view output){return output=="{\"error\":\"provider-quota\"}\n429";}
bool cloudGatewayConfigured() noexcept {
#ifdef SYSPULSE_SYNTHESIS_URL
 return true;
#else
 return false;
#endif
}
namespace {
thread_local std::string onlineDiagnostic="not attempted";
std::optional<std::string> captureOnlineResponse(std::vector<std::string> args,unsigned seconds,std::size_t bodyLimit,int inputFd=-1,const OnlineAttempt* gatewayAttempt=nullptr){
    if(args.empty()||args.front()!="/usr/bin/curl")return {};
    // Only fixed gateway calls need the exact 429 body. Curl still rejects
    // redirects at the admission layer; no error body is returned as evidence.
    args.erase(std::remove(args.begin(),args.end(),"--fail"),args.end());
    args.insert(args.end()-1,{"--write-out","\n%{http_code}"});
    int code=-1;auto result=captureDiagnosticCommand(std::move(args),false,seconds,inputFd,&code);
    if(!result){onlineDiagnostic=code==6?"DNS resolution failed":code==7?"connection failed":code==28||code==-2?"request timed out":code==35||code==60?"TLS verification/connection failed":code==-3||code==63?"response exceeds limit":code<0?"local capture unavailable":"curl exit "+std::to_string(code);return {};}
    onlineDiagnostic="invalid HTTP frame";if(result->size()>=4&&(*result)[result->size()-4]=='\n'){const auto status=result->substr(result->size()-3);if(std::all_of(status.begin(),status.end(),[](char c){return c>='0'&&c<='9';}))onlineDiagnostic="HTTP "+status;} 
    if(gatewayAttempt&&result&&isGatewayQuotaFrame(*result)){
        onlineDiagnostic="HTTP 429 gateway quota";(void)finishGatewayQuota(*gatewayAttempt);return {};
    }
    if(gatewayAttempt&&result&&isProviderQuotaFrame(*result)){
        onlineDiagnostic="HTTP 429 upstream quota";(void)finishProviderQuota(*gatewayAttempt);return {};
    }
    return result?admitOnlineHttp200(*result,bodyLimit):std::nullopt;
}
}
std::string onlineAttemptDiagnostic(){return onlineDiagnostic;}
// Explicitly consented public GET; fixed origins/projects, no credentials, local
// report, proxy, curl config, redirects or arbitrary URLs. iid=0 searches issues.
std::optional<std::string> capturePublicIssueResearch(unsigned source,unsigned iid){
    constexpr const char* bases[]={"https://gitlab.xfce.org/api/v4/projects/xfce%2Fxfce4-settings/issues","https://gitlab.freedesktop.org/api/v4/projects/libinput%2Flibinput/issues"};
    if(source>=2||iid>10000000)return {};
    std::string url=bases[source];if(iid)url+="/"+std::to_string(iid)+"/notes?per_page=5&order_by=created_at&sort=desc";else url+=source==0?"?scope=all&search=drag&per_page=5&order_by=updated_at&sort=desc":"?scope=all&search=button&per_page=5&order_by=updated_at&sort=desc";
    return captureOnlineResponse({"/usr/bin/curl","--disable","--noproxy","*","--proto","=https","--max-redirs","0","--connect-timeout","3","--max-time","10","--max-filesize","262144","--fail","--silent","--show-error","--header","Accept: application/json",url},12,262144);
}
// Read-only canonical documentation URLs. No redirect or arbitrary URL admission.
std::string_view officialResearchUrl(unsigned category){
    constexpr std::string_view sources[]={"https://docs.kernel.org/accounting/psi.html","https://docs.kernel.org/hwmon/sysfs-interface.html","https://wayland.freedesktop.org/libinput/doc/latest/reporting-bugs.html","https://wiki.debian.org/SecureApt","https://ubuntu.com/security/notices?release=noble","https://docs.kernel.org/admin-guide/RAS/main.html"};
    return category<6?sources[category]:std::string_view{};
}
std::optional<std::string> captureOfficialResearch(unsigned category){
    const auto url=officialResearchUrl(category);if(url.empty())return {};
    return captureOnlineResponse({"/usr/bin/curl","--disable","--noproxy","*","--proto","=https","--max-redirs","0","--connect-timeout","3","--max-time","10","--max-filesize","240000","--fail","--silent","--show-error","--compressed",std::string(url)},12,240000);
}
// Fixed public queries; no machine evidence in URLs, no account or key.
std::optional<std::string> captureCommunityResearch(unsigned category){
    constexpr const char* queries[]={"ext4%20filesystem%20error%20recovery","dpkg%20broken%20packages","systemd%20failed%20service","XFCE%20driver%20input%20problem","linux%20filesystem%20inode%20space","linux%20memory%20pressure%20OOM","linux%20temperature%20sensor%20thermal","Ubuntu%20security%20package%20update","linux%20backup%20restore%20verify"};
    if(category>=9)return {};
    return captureOnlineResponse({"/usr/bin/curl","--disable","--noproxy","*","--proto","=https","--max-redirs","0","--connect-timeout","3","--max-time","10","--max-filesize","262144","--fail","--silent","--show-error","--compressed",std::string("https://api.stackexchange.com/2.3/search/advanced?site=askubuntu&pagesize=3&sort=relevance&accepted=true&q=")+queries[category]},12,262144);
}
std::optional<std::string> captureCommunityAnswer(unsigned id){
    if(id<1||id>1000000000)return {};
    return captureOnlineResponse({"/usr/bin/curl","--disable","--noproxy","*","--proto","=https","--max-redirs","0","--connect-timeout","3","--max-time","10","--max-filesize","262144","--fail","--silent","--show-error","--compressed","https://api.stackexchange.com/2.3/answers/"+std::to_string(id)+"?site=askubuntu&filter=withbody"},12,262144);
}
// Fixed documented anonymous routes; no credentials, proxies, redirects or paid fallback.
std::optional<std::string> captureAnonymousModels(){
    onlineDiagnostic="catalog: local prerequisites or cooldown";
    if(!getuid()||getuid()!=geteuid()||getgid()!=getegid() )return {};
    auto attempt=beginOnlineAttempt(6,&onlineDiagnostic);if(!attempt)return {};
    auto raw=captureOnlineResponse({"/usr/bin/curl","--disable","--noproxy","*","--proto","=https","--connect-timeout","5","--max-time","10","--max-filesize","262144","--fail","--silent","https://oai.aihorde.net/v1/models"},12,262144);
    finishOnlineAttempt(*attempt,raw&&anonymousModel(*raw).has_value());return raw;
}
std::optional<std::string> captureHostedAdvisory(unsigned tier,std::string_view model,std::string_view report,std::string_view sources){
    onlineDiagnostic="local prerequisites, request admission or cooldown";
    if(!anonymousTierEnabled(tier)||!getuid()||getuid()!=geteuid()||getgid()!=getegid())return {};
#ifndef SYSPULSE_SYNTHESIS_URL
    if(tier==4)return {};
#endif
    auto body=anonymousRequest(tier,model,report,sources);if(!body||body->size()>32768)return {};
    int fd=detail::sealedRequest(*body);if(fd<0)return {};
    struct Fd{int n;~Fd(){close(n);}} cleanup{fd};
    auto attempt=beginOnlineAttempt(tier,&onlineDiagnostic);if(!attempt)return {};
    std::vector<std::string> args={"/usr/bin/curl","--disable","--noproxy","*","--proto","=https","--max-redirs","0","--connect-timeout","5","--max-time","75","--max-filesize","65536","--fail","--silent","--header","Content-Type: application/json","--data-binary","@-"};
    if(tier==0){args.emplace_back("--header");args.emplace_back("Authorization: Bearer 0000000000");args.emplace_back("--header");args.emplace_back("X-Title: SysPulse");args.emplace_back("https://oai.aihorde.net/v1/chat/completions");}
    else if(tier==1) args.emplace_back("https://oai.endpoints.kepler.ai.cloud.ovh.net/v1/chat/completions");
    else if(tier==2) args.emplace_back("https://ai-gateway.kilo.ai/api/v1/chat/completions");
    else if(tier==3) args.emplace_back("https://api.jarvisclaw.ai/v1/chat/completions");
#ifdef SYSPULSE_SYNTHESIS_URL
    else if(tier==4) args.emplace_back("https://syspulse-ai-intelligence-r88.sudipdasin.workers.dev/api/advisory");
#endif
    else return {};
    auto raw=captureOnlineResponse(std::move(args),80,65536,fd,tier==4?&*attempt:nullptr);
    auto vote=raw?anonymousProviderVotes(tier,model,*raw):std::nullopt;
    finishOnlineAttempt(*attempt,vote&&relevantProviderVote(report,*vote));return raw;
}
// No URL or credentials from the user, environment, model or diagnostic report.
std::optional<std::string> captureSynthesis(std::string_view request){
    onlineDiagnostic="local prerequisites, request admission or cooldown";
#ifndef SYSPULSE_SYNTHESIS_URL
    (void)request;return {};
#else
    if(!getuid()||getuid()!=geteuid()||getgid()!=getegid()||!validSynthesisEnvelope(request))return {};
    const auto envelope=request;
    int fd=detail::sealedRequest(request);if(fd<0)return {};
    struct Fd{int n;~Fd(){close(n);}} cleanup{fd};
    auto attempt=beginOnlineAttempt(5,&onlineDiagnostic);if(!attempt)return {};
    auto raw=captureOnlineResponse({"/usr/bin/curl","--disable","--noproxy","*","--proto","=https","--max-redirs","0","--connect-timeout","5","--max-time","28","--max-filesize","2048","--fail","--silent","--header","Content-Type: application/json","--data-binary","@-",SYSPULSE_SYNTHESIS_URL},30,2048,fd,&*attempt);
    // A 200 alone is not provider recovery. Independently validate the typed reply.
    finishOnlineAttempt(*attempt,raw&&validSynthesisReply(envelope,*raw));return raw;
#endif
}
// Fixed, ordinary-user SMART route; no arbitrary executable or extra arguments.
std::string captureSmartDisk(const std::string& name){
    auto args=smartReadArguments(name);
    if(args.empty()||getuid()==0||getuid()!=geteuid()||!adminTrustedExecutable("/usr/sbin/smartctl"))return "Unavailable: smartctl or ordinary-account access required.";
    std::vector<char*> argv;for(auto& a:args)argv.push_back(a.data());argv.push_back(nullptr);
    auto result=capture(argv.data(),{131072,128u*1024u*1024u,3,std::chrono::seconds(5)},true);
    if(result.status!=CaptureStatus::Success)return result.status==CaptureStatus::Timeout?"Unknown: probe timed out.":result.status==CaptureStatus::Overflow?"Unknown: output limit exceeded.":"Unknown: probe failed or interrupted.";
    const unsigned code=static_cast<unsigned>(WEXITSTATUS(result.childStatus));
    if(code==126||code==127)return "Unknown: probe setup or execution failed.";
    return smartLiveAssessment(result.bytes,code);
}
#ifdef SYSPULSE_ARCHIVE_FAULT_FIXTURE
// Test-only controlled executable route, with small bounds for deterministic failure tests.
int archiveFaultFixture(char* const argv[],std::size_t limit,unsigned millis,int& childStatus,std::string& bytes,bool allowNonzero){
    auto result=capture(argv,{limit,128u*1024u*1024u,1,std::chrono::milliseconds(millis),1024},allowNonzero);
    childStatus=result.childStatus;bytes=std::move(result.bytes);return static_cast<int>(result.status);
}
#endif
}
