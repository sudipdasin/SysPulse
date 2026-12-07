// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/desktop.hpp"
#include "syspulse/native/report_pdf.hpp"
#include "syspulse/native/technology_packages.hpp"
#include "syspulse/native/maintenance_insights.hpp"
#include "syspulse/native/mount_health.hpp"
#include "syspulse/native/storage_recovery.hpp"
#include "syspulse/native/kernel_evidence.hpp"
#include "syspulse/native/hardware_evidence.hpp"
#include "syspulse/native/resource_evidence.hpp"
#include "syspulse/native/device_health.hpp"
#include "syspulse/native/intelligent_diagnosis.hpp"
#include "syspulse/native/admin_session.hpp"
#include <sstream>
#include <iomanip>
#include <locale>
#include <ctime>
#include <cmath>
#include <algorithm>
#if defined(__linux__)
#include <unistd.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/random.h>
#include <fcntl.h>
#include <pwd.h>
#include <spawn.h>
#include <cerrno>
extern char **environ;
#endif
namespace syspulse::native {
const std::array<DesktopTool,12>& desktopTools() noexcept {
    static constexpr std::array<DesktopTool,12> tools{{
        {"XFCE settings","/usr/bin/xfce4-settings-manager"},
        {"Display settings","/usr/bin/xfce4-display-settings"},
        {"Keyboard settings","/usr/bin/xfce4-keyboard-settings"},
        {"Mouse / touchpad","/usr/bin/xfce4-mouse-settings"},
        {"Appearance","/usr/bin/xfce4-appearance-settings"},
        {"Window manager","/usr/bin/xfwm4-tweaks-settings"},
        {"Power settings","/usr/bin/xfce4-power-manager-settings"},
        {"Session and startup","/usr/bin/xfce4-session-settings"},
        {"Disks and SMART","/usr/bin/gnome-disks"},
        {"Snapshot manager","/usr/bin/timeshift-gtk"},
        {"Firewall settings","/usr/bin/gufw"},
        {"Disk usage analyzer","/usr/bin/baobab"}
    }};return tools;
}
bool desktopAvailable(std::size_t index) noexcept {
#if defined(__linux__)
    if(index>=desktopTools().size())return false;
    const auto* path=desktopTools()[index].path;struct stat st{};
    return !stat(path,&st)&&S_ISREG(st.st_mode)&&st.st_uid==0&&!(st.st_mode&0022)&&!access(path,X_OK);
#else
    (void)index;return false;
#endif
}
DesktopLauncher::DesktopLauncher(){children_.reserve(12);}
void DesktopLauncher::reap() noexcept {
#if defined(__linux__)
    for(auto it=children_.begin();it!=children_.end();){int status{};auto r=waitpid(*it,&status,WNOHANG);if(r==*it||(r<0&&errno==ECHILD)){if(*it==repairChild_)repairChild_=-1;it=children_.erase(it);}else ++it;}
#endif
}
bool DesktopLauncher::launch(std::size_t index){
#if defined(__linux__)
    reap();if(!getuid()||getuid()!=geteuid()||getgid()!=getegid()||children_.size()>=12||!desktopAvailable(index))return false;
    const auto* path=desktopTools()[index].path;char* argv[]={const_cast<char*>(path),nullptr};pid_t child{};
    posix_spawn_file_actions_t actions;if(posix_spawn_file_actions_init(&actions))return false;
    int e=posix_spawn_file_actions_addopen(&actions,0,"/dev/null",O_RDONLY,0);
    if(!e)e=posix_spawn_file_actions_addopen(&actions,1,"/dev/null",O_WRONLY,0);
    if(!e)e=posix_spawn_file_actions_addopen(&actions,2,"/dev/null",O_WRONLY,0);
    if(!e)e=posix_spawn(&child,path,&actions,nullptr,argv,environ);
    posix_spawn_file_actions_destroy(&actions);if(e)return false;children_.push_back(child);return true;
#else
    (void)index;return false;
#endif
}
bool DesktopLauncher::launchSoftware(bool advanced){
#if defined(__linux__)
    reap();if(!getuid()||getuid()!=geteuid()||getgid()!=getegid()||children_.size()>=12)return false;
    const char* path=advanced?"/usr/bin/synaptic-pkexec":"/usr/bin/mintinstall";
    if(advanced&&!adminTrustedExecutable(path))path="/usr/sbin/synaptic-pkexec";
    if(!adminTrustedExecutable(path))return false;
    char* argv[]={const_cast<char*>(path),nullptr};pid_t child{};
    posix_spawn_file_actions_t actions;if(posix_spawn_file_actions_init(&actions))return false;
    int e=posix_spawn_file_actions_addopen(&actions,0,"/dev/null",O_RDONLY,0);
    if(!e)e=posix_spawn_file_actions_addopen(&actions,1,"/dev/null",O_WRONLY,0);
    if(!e)e=posix_spawn_file_actions_addopen(&actions,2,"/dev/null",O_WRONLY,0);
    if(!e)e=posix_spawn_file_actions_addclosefrom_np(&actions,3);
    if(!e)e=posix_spawn(&child,path,&actions,nullptr,argv,environ);
    posix_spawn_file_actions_destroy(&actions);if(e)return false;children_.push_back(child);return true;
#else
    (void)advanced;return false;
#endif
}
bool DesktopLauncher::launchCacheCleaner(){
#if defined(__linux__)
    reap();const char* path="/usr/bin/bleachbit";if(!getuid()||getuid()!=geteuid()||getgid()!=getegid()||children_.size()>=12||!adminTrustedExecutable(path))return false;
    char* argv[]={const_cast<char*>(path),nullptr};pid_t child{};
    posix_spawn_file_actions_t actions;if(posix_spawn_file_actions_init(&actions))return false;
    int e=posix_spawn_file_actions_addopen(&actions,0,"/dev/null",O_RDONLY,0);
    if(!e)e=posix_spawn_file_actions_addopen(&actions,1,"/dev/null",O_WRONLY,0);
    if(!e)e=posix_spawn_file_actions_addopen(&actions,2,"/dev/null",O_WRONLY,0);
    if(!e)e=posix_spawn_file_actions_addclosefrom_np(&actions,3);
    if(!e)e=posix_spawn(&child,path,&actions,nullptr,argv,environ);
    posix_spawn_file_actions_destroy(&actions);if(e)return false;children_.push_back(child);return true;
#else
    return false;
#endif
}
bool DesktopLauncher::launchTechnologySetup(std::string_view id){
#if defined(__linux__)
    reap();const char* path="/usr/bin/syspulse-native-setup";const std::string package(technologyInstallPackage(id));
    if(package.empty()||!getuid()||getuid()!=geteuid()||getgid()!=getegid()||children_.size()>=12||!adminTrustedExecutable(path))return false;
    char select[]="--select-tool";char* argv[]={const_cast<char*>(path),select,const_cast<char*>(package.c_str()),nullptr};pid_t child{};
    posix_spawn_file_actions_t actions;if(posix_spawn_file_actions_init(&actions))return false;
    int e=posix_spawn_file_actions_addopen(&actions,0,"/dev/null",O_RDONLY,0);
    if(!e)e=posix_spawn_file_actions_addopen(&actions,1,"/dev/null",O_WRONLY,0);
    if(!e)e=posix_spawn_file_actions_addopen(&actions,2,"/dev/null",O_WRONLY,0);
    if(!e)e=posix_spawn_file_actions_addclosefrom_np(&actions,3);
    if(!e)e=posix_spawn(&child,path,&actions,nullptr,argv,environ);
    posix_spawn_file_actions_destroy(&actions);if(e)return false;children_.push_back(child);return true;
#else
    (void)id;return false;
#endif
}
bool DesktopLauncher::research(){
#if defined(__linux__)
    reap();if(!getuid()||getuid()!=geteuid()||getgid()!=getegid()||children_.size()>=12||!adminTrustedExecutable("/usr/bin/xdg-open"))return false;
    char* argv[]={const_cast<char*>("/usr/bin/xdg-open"),const_cast<char*>(diagnosticResearchUrl()),nullptr};pid_t child{};
    posix_spawn_file_actions_t actions;if(posix_spawn_file_actions_init(&actions))return false;
    int e=posix_spawn_file_actions_addopen(&actions,0,"/dev/null",O_RDONLY,0);
    if(!e)e=posix_spawn_file_actions_addopen(&actions,1,"/dev/null",O_WRONLY,0);
    if(!e)e=posix_spawn_file_actions_addopen(&actions,2,"/dev/null",O_WRONLY,0);
    if(!e)e=posix_spawn_file_actions_addclosefrom_np(&actions,3);
    if(!e)e=posix_spawn(&child,argv[0],&actions,nullptr,argv,environ);
    posix_spawn_file_actions_destroy(&actions);if(e)return false;children_.push_back(child);return true;
#else
    return false;
#endif
}
bool DesktopLauncher::launchRepairPass(bool graphics){
#if defined(__linux__)
    reap();if(!getuid()||getuid()!=geteuid()||getgid()!=getegid()||repairChild_>=0||children_.size()>=12||!adminTrustedExecutable("/usr/bin/xfce4-terminal")||!adminTrustedExecutable("/usr/bin/syspulse-native-inspect"))return false;
    // A separate, visible process with its own reviewed authorization lifecycle.
    // No command string, shell expansion, model input, or implicit consent.
    char terminal[]="/usr/bin/xfce4-terminal",server[]="--disable-server",hold[]="--hold",title[]="--title=SysPulse repair pass",execute[]="--execute",inspect[]="/usr/bin/syspulse-native-inspect",mode[]="--autonomous-repair-all";
    char guided[]="--guided-auto-repair",symptom[]="graphics-compositor";
    char* argv[]={terminal,server,hold,title,execute,inspect,graphics?guided:mode,graphics?symptom:nullptr,nullptr};pid_t child{};
    posix_spawn_file_actions_t actions;if(posix_spawn_file_actions_init(&actions))return false;
    int e=posix_spawn_file_actions_addopen(&actions,0,"/dev/null",O_RDONLY,0);
    if(!e)e=posix_spawn_file_actions_addopen(&actions,1,"/dev/null",O_WRONLY,0);
    if(!e)e=posix_spawn_file_actions_addopen(&actions,2,"/dev/null",O_WRONLY,0);
    if(!e)e=posix_spawn_file_actions_addclosefrom_np(&actions,3);
    if(!e)e=posix_spawn(&child,terminal,&actions,nullptr,argv,environ);
    posix_spawn_file_actions_destroy(&actions);if(e)return false;children_.push_back(child);repairChild_=child;return true;
#else
    (void)graphics;return false;
#endif
}
std::string healthReport(const HealthEvidence& e,const PressureEvidence& p,const Inspection& inventory){
    std::ostringstream out;out.imbue(std::locale::classic());out<<"SysPulse local system health report\n";
    const auto now=std::time(nullptr);std::tm tm{};
#if defined(__linux__)
    if(gmtime_r(&now,&tm))out<<"UTC: "<<std::put_time(&tm,"%Y-%m-%dT%H:%M:%SZ")<<'\n';
#else
    (void)now;(void)tm;
#endif
    out<<"Read-only snapshot; not a repair or security guarantee.\n";
    auto quantity=[&](const char* label,const std::optional<std::uint64_t>& value){out<<label<<": ";if(value)out<<*value;else out<<"unknown";out<<'\n';};
    const bool valid=e.memory&&e.memory->totalKiB&&e.memory->availableKiB<=e.memory->totalKiB;
    quantity("RAM total KiB",valid?std::optional<std::uint64_t>(e.memory->totalKiB):std::nullopt);
    quantity("RAM available KiB",valid?std::optional<std::uint64_t>(e.memory->availableKiB):std::nullopt);
    quantity("Swap total KiB",valid?e.memory->swapTotalKiB:std::nullopt);
    quantity("Swap used KiB",valid&&e.memory->swapTotalKiB&&e.memory->swapUsedKiB&&*e.memory->swapUsedKiB<=*e.memory->swapTotalKiB?e.memory->swapUsedKiB:std::nullopt);
    quantity("Root total bytes",triage::valid(e.rootBytes)?std::optional<std::uint64_t>(e.rootBytes->total):std::nullopt);
    quantity("Root available bytes",triage::valid(e.rootBytes)?std::optional<std::uint64_t>(e.rootBytes->available):std::nullopt);
    quantity("CPU core rows",inventory.cpuAvailable?std::optional<std::uint64_t>(inventory.cores.size()):std::nullopt);
    quantity("Readable process rows (not total)",inventory.processAvailable?std::optional<std::uint64_t>(inventory.processes.size()):std::nullopt);
    if(inventory.processTruncated)out<<"Process inventory incomplete (capped or unreadable rows).\n";
    auto pressure=[&](const char* label,const std::optional<Pressure>& v){out<<label<<": ";if(v&&std::isfinite(v->some.avg10)&&v->some.avg10>=0&&v->some.avg10<=100)out<<std::fixed<<std::setprecision(2)<<v->some.avg10<<"%";else out<<"unknown";out<<'\n';};
    pressure("CPU stall avg10",p.cpu);pressure("Memory stall avg10",p.memory);pressure("I/O stall avg10",p.io);
#if defined(__linux__)
    out<<storageRecoveryReport(collectStorageRecovery());if(storagePersistentHold())out<<"Persistent account recovery hold or unavailable private state; verify offline recovery before clearing.\n";out<<tuningReport(e,p,collectTuning())<<powerReport()<<mountHealthReport(collectMountHealth())<<kernelEvidenceReport(collectKernelEvidence(),inventory)<<thermalEvidenceReport(collectThermalEvidence())<<resourceEvidenceReport(p,collectResourceEvidence())<<deviceHealthReport(collectDeviceHealth())<<networkHealthReport(collectNetworkHealth());
#endif
    for(const auto& f:assessHealth(e)){const char* state="unknown";switch(f.severity){case triage::Severity::Ok:state="ok";break;case triage::Severity::Info:state="info";break;case triage::Severity::Warning:state="warning";break;case triage::Severity::Critical:state="critical";break;case triage::Severity::Unknown:break;}out<<state<<": "<<f.advice<<'\n';}
    return out.str();
}
namespace {
#if defined(__linux__)
bool sameEvidenceInode(const struct stat& a,const struct stat& b){return S_ISREG(a.st_mode)&&S_ISREG(b.st_mode)&&a.st_dev==b.st_dev&&a.st_ino==b.st_ino;}
bool sameEvidenceState(const struct stat& a,const struct stat& b){return sameEvidenceInode(a,b)&&a.st_mode==b.st_mode&&a.st_uid==b.st_uid&&a.st_gid==b.st_gid&&a.st_nlink==b.st_nlink&&a.st_size==b.st_size&&a.st_mtim.tv_sec==b.st_mtim.tv_sec&&a.st_mtim.tv_nsec==b.st_mtim.tv_nsec&&a.st_ctim.tv_sec==b.st_ctim.tv_sec&&a.st_ctim.tv_nsec==b.st_ctim.tv_nsec;}
bool privateEvidenceDirectory(int fd){struct stat st{};return !fstat(fd,&st)&&S_ISDIR(st.st_mode)&&st.st_uid==getuid()&&!(st.st_mode&0022);}
bool evidenceDirectoryNamed(int fd,const std::string& path){struct stat pinned{},named{};return !fstat(fd,&pinned)&&!lstat(path.c_str(),&named)&&S_ISDIR(pinned.st_mode)&&S_ISDIR(named.st_mode)&&pinned.st_dev==named.st_dev&&pinned.st_ino==named.st_ino;}
// Verify the pinned descriptor, exact bytes and the public name. Shared filesystems
// need not enforce private permissions, so they never yield a durable receipt.
bool verifyEvidenceBytes(int dir,int file,const std::string& name,const std::string& text,bool privateFile,nlink_t links){
    struct stat before{},after{},named{};
    if(fstat(file,&before)||!S_ISREG(before.st_mode)||before.st_size!=static_cast<off_t>(text.size())||(privateFile&&(before.st_uid!=getuid()||(before.st_mode&07777)!=0600||before.st_nlink!=links||!privateEvidenceDirectory(dir))))return false;
    std::array<char,16384> buffer{};std::size_t offset=0;
    while(offset<text.size()){const auto want=std::min(buffer.size(),text.size()-offset);const auto n=pread(file,buffer.data(),want,static_cast<off_t>(offset));if(n<0&&errno==EINTR)continue;if(n<=0||!std::equal(buffer.data(),buffer.data()+n,text.data()+offset))return false;offset+=static_cast<std::size_t>(n);}
    return !fstat(file,&after)&&sameEvidenceState(before,after)&&!fstatat(dir,name.c_str(),&named,AT_SYMLINK_NOFOLLOW)&&sameEvidenceState(after,named)&&(!privateFile||privateEvidenceDirectory(dir));
}
bool removeOwnedEvidenceStage(int dir,int file,const std::string& name){struct stat pinned{},named{};return !fstat(file,&pinned)&&!fstatat(dir,name.c_str(),&named,AT_SYMLINK_NOFOLLOW)&&sameEvidenceInode(pinned,named)&&unlinkat(dir,name.c_str(),0)==0;}
ReportOutcome writePrivateEvidence(int fd,const std::string& home,const std::string& text,bool receipt,bool pdf=false){
    ReportOutcome result;result.message=receipt?"Private recovery receipt not saved.":"Report not saved.";
    if(text.empty()||text.size()>(receipt?16384u:pdf?8u*1024u*1024u:192u*1024u)||(!pdf&&text.find('\0')!=text.npos))return result;
    unsigned char random[12]{};if(getrandom(random,sizeof random,0)!=static_cast<ssize_t>(sizeof random))return result;const char* hex="0123456789abcdef";std::string name=receipt?"receipt-":"SysPulse-health-";for(auto b:random){name+=hex[b>>4];name+=hex[b&15];}name+=pdf?".pdf":".txt";const auto tmp="."+name+".tmp";
    int file=openat(fd,tmp.c_str(),O_RDWR|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);if(file<0)return result;
    struct Temp{int dir,file;const std::string& name;~Temp(){removeOwnedEvidenceStage(dir,file,name);close(file);}} temp{fd,file,tmp};
    struct stat reportStat{};if(fstat(file,&reportStat)||!S_ISREG(reportStat.st_mode)||reportStat.st_uid!=getuid()||(reportStat.st_mode&07777)!=0600||reportStat.st_nlink!=1){result.message="Current filesystem cannot enforce private reports; no report published.";result.needsSharedConsent=!receipt;return result;}
    std::size_t offset=0;while(offset<text.size()){auto n=write(file,text.data()+offset,text.size()-offset);if(n<0&&errno==EINTR)continue;if(n<=0)return result;offset+=static_cast<std::size_t>(n);}
    if(fsync(file)||!verifyEvidenceBytes(fd,file,tmp,text,true,1)||!evidenceDirectoryNamed(fd,home)){result.message="Private report staging integrity uncertain; no verified report published.";return result;}
    if(linkat(fd,tmp.c_str(),fd,name.c_str(),0)){if(errno==EPERM||errno==EOPNOTSUPP||errno==EXDEV||errno==ENOSYS){result.message="Filesystem cannot publish a private report atomically.";result.needsSharedConsent=!receipt;}return result;}
    result.path=home+"/"+name;
    if(!verifyEvidenceBytes(fd,file,name,text,true,2)){result.message="Report publication integrity uncertain; inspect locally: "+name;return result;}
    const bool removed=removeOwnedEvidenceStage(fd,file,tmp);const bool synced=fsync(fd)==0;
    if(!verifyEvidenceBytes(fd,file,name,text,true,removed?1:2)||!evidenceDirectoryNamed(fd,home)){result.message="Report publication integrity uncertain; inspect locally: "+name;return result;}
    result.published=true;result.durable=removed&&synced;result.message=result.durable?(receipt?"Private recovery receipt saved in ~/.syspulse-native-receipts/: ":"Report saved in current directory: ")+name:"Report published; verify directory sync or temporary cleanup: "+name;
    return result;
}
#endif
}
ReportOutcome exportHealthReport(const std::string& text,ReportFormat format){ReportOutcome result;result.message="Report not saved.";
#if defined(__linux__)
    if(!getuid()||getuid()!=geteuid()||getgid()!=getegid()||text.empty()||text.size()>192u*1024u||text.find('\0')!=text.npos)return result;
    std::array<char,4096> cwd{};if(!getcwd(cwd.data(),cwd.size()))return result;
    int fd=open(".",O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);if(fd<0)return result;
    struct Guard{int fd;~Guard(){close(fd);}} guard{fd};
    struct stat st{};if(fstat(fd,&st)||st.st_uid!=getuid()||(st.st_mode&0022)){result.message="Current directory is not private/owned; no report written.";result.needsSharedConsent=true;return result;}
    if(format==ReportFormat::Pdf){auto pdf=renderReportPdf(text);if(!pdf){result.message="PDF unavailable or report exceeds rendering limits; use text export.";return result;}return writePrivateEvidence(fd,cwd.data(),*pdf,false,true);}
    return writePrivateEvidence(fd,cwd.data(),text,false);
#else
    (void)text;(void)format;return result;
#endif
}
ReportOutcome savePrivateRepairReceipt(const std::string& text){
    ReportOutcome result;result.message="Private recovery receipt not saved.";
#if defined(__linux__)
    if(!getuid()||getuid()!=geteuid()||getgid()!=getegid()||text.empty()||text.size()>16384||text.find('\0')!=text.npos)return result;
    struct passwd account{},*pw=nullptr;std::array<char,16384> buf{};
    if(getpwuid_r(getuid(),&account,buf.data(),buf.size(),&pw)||!pw||!pw->pw_dir||pw->pw_dir[0]!='/')return result;
    const std::string home(pw->pw_dir);struct Guard{int fd;~Guard(){if(fd>=0)close(fd);}} dir{open("/",O_RDONLY|O_DIRECTORY|O_CLOEXEC)};
    if(dir.fd<0)return result;
    for(std::size_t pos=1,depth=0;pos<home.size();){const auto end=home.find('/',pos);const auto part=home.substr(pos,end==home.npos?home.npos:end-pos);if(++depth>128||part.empty()||part=="."||part=="..")return result;const int next=openat(dir.fd,part.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);if(next<0)return result;close(dir.fd);dir.fd=next;if(end==home.npos)break;pos=end+1;}
    struct stat st{};if(fstat(dir.fd,&st)||st.st_uid!=getuid()||(st.st_mode&0022))return result;
    constexpr const char* name=".syspulse-native-receipts";
    if(mkdirat(dir.fd,name,0700)&&errno!=EEXIST)return result;
    Guard folder{openat(dir.fd,name,O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC)};
    if(folder.fd<0||fstat(folder.fd,&st)||st.st_uid!=getuid()||(st.st_mode&0777)!=0700||fsync(dir.fd))return result;
    return writePrivateEvidence(folder.fd,home+"/"+name,text,true);
#else
    (void)text;return result;
#endif
}
ReportOutcome exportSharedHealthReport(const std::string& text,ReportFormat format){
    ReportOutcome result;result.message="Shared report not saved.";
#if defined(__linux__)
    if(!getuid()||getuid()!=geteuid()||getgid()!=getegid()||text.empty()||text.size()>192u*1024u||text.find('\0')!=text.npos)return result;
    std::array<char,4096> cwd{};if(!getcwd(cwd.data(),cwd.size()))return result;
    const bool pdf=format==ReportFormat::Pdf;std::optional<std::string> rendered;
    if(pdf){rendered=renderReportPdf(text);if(!rendered){result.message="PDF unavailable or report exceeds rendering limits; use text export.";return result;}}
    const auto& payload=pdf?*rendered:text;
    const int dir=open(".",O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);if(dir<0)return result;
    struct Guard{int fd;~Guard(){if(fd>=0)close(fd);}} directory{dir};
    unsigned char random[12]{};if(getrandom(random,sizeof random,0)!=static_cast<ssize_t>(sizeof random))return result;
    const char* hex="0123456789abcdef";std::string name="SysPulse-health-shared-";for(auto b:random){name+=hex[b>>4];name+=hex[b&15];}name+=pdf?".pdf":".txt";
    const int fd=openat(dir,name.c_str(),O_RDWR|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);if(fd<0)return result;
    Guard file{fd};struct stat st{};result.path=std::string(cwd.data())+"/"+name;
    // Shared filesystems may not preserve owner, permissions or hard links. Never
    // use a shared export as authorization/recovery evidence, and never overwrite.
    if(fstat(fd,&st)||!S_ISREG(st.st_mode)){result.message="Created shared file identity uncertain; inspect locally.";return result;}
    std::size_t offset=0;while(offset<payload.size()){auto n=write(fd,payload.data()+offset,payload.size()-offset);if(n<0&&errno==EINTR)continue;if(n<=0){result.message="Partial shared report may remain; inspect current directory.";return result;}offset+=static_cast<std::size_t>(n);}
    if(fsync(fd)||!verifyEvidenceBytes(dir,fd,name,payload,false,0)){result.message="Shared report durability or identity uncertain; inspect locally.";return result;}
    const bool synced=fsync(dir)==0;
    if(!verifyEvidenceBytes(dir,fd,name,payload,false,0)||!evidenceDirectoryNamed(dir,cwd.data())){result.message="Shared report integrity uncertain; inspect locally.";return result;}
    result.published=true;result.durable=false; // deliberately not a private durable repair receipt
    result.message=(synced?"Shared report saved in current directory (privacy not guaranteed): ":"Shared report written; directory sync unavailable: ")+name;
#else
    (void)text;(void)format;
#endif
    return result;
}

}
