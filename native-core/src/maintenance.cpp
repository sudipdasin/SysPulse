// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/maintenance.hpp"
#include "syspulse/native/intelligent_diagnosis.hpp"
#include "syspulse/native/apt_plan.hpp"
#include "syspulse/native/offline_storage.hpp"
#include "syspulse/native/archive_admission.hpp"
#include "syspulse/native/desktop.hpp"
#include "syspulse/native/system_tools.hpp"
#include <algorithm>
#include <sstream>
#include <set>
#if defined(__linux__)
#include "syspulse/native/admin_session.hpp"
#include "syspulse/native/autonomous_repair.hpp"
#include "syspulse/native/usb_recovery.hpp"
#include "syspulse/native/storage_recovery.hpp"
#include "syspulse/native/child_capture.hpp"
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <cerrno>
#include <array>
#include <cstdlib>
#endif
namespace syspulse::native {
namespace {bool unitOk(const std::string& n){return n.size()>8&&n.size()<=128&&n.front()!='-'&&n.substr(n.size()-8)==".service"&&std::all_of(n.begin(),n.end(),[](unsigned char c){return(c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='.'||c=='_'||c=='-'||c=='@';});}}
std::optional<Command> commandFor(Operation a,const std::string& unit){
#if defined(__linux__)
    // This synthetic command is dispatched only by the typed broker, never as a root shell.
    if(a==Operation::ApplyAutonomousPackageRepair){if(!validPlanToken(unit))return {};return Command{"/usr/bin/pkexec",{"/usr/bin/syspulse-native-package-helper","autonomous-repair",unit},true};}
    if(a==Operation::RecoverUsbPower){if(!validUsbPowerToken(unit))return {};return Command{"/usr/bin/pkexec",{"/usr/bin/syspulse-native-admin-session","--recover-usb-power",unit},true};}
    if(a==Operation::RecoverDnsCache){if(!validDnsRecoveryToken(unit))return {};return Command{"/usr/bin/pkexec",{"/usr/bin/syspulse-native-admin-session","--recover-dns-cache",unit},true};}
    if(a==Operation::RecoverStockSystemService){if(!stockServiceRecoverySlot(unit))return {};return Command{"/usr/bin/pkexec",{"/usr/bin/syspulse-native-admin-session","--recover-stock-service",unit},true};}
#endif
    if(a==Operation::StartService||a==Operation::StopService){if(!unitOk(unit))return {};return Command{"/usr/bin/systemctl",{"--user","--no-ask-password","--no-pager",a==Operation::StartService?"start":"stop",unit},false};}
    if(a==Operation::RestartUserService){if(!unitOk(unit))return {};return Command{"/usr/bin/systemctl",{"--user","--no-ask-password","--no-pager","restart",unit},false};}
    if(a==Operation::StartSystemService||a==Operation::StopSystemService||a==Operation::RestartSystemService){
        if(!unitOk(unit))return {};
        // Refuse stop/restart of foundational system units; recovery of a failed service can still be attempted by start.
        const bool critical=unit.rfind("systemd-",0)==0||unit.rfind("dbus",0)==0||unit=="mount-linux-drive.service"||unit=="polkit.service"||unit=="NetworkManager.service"||unit=="display-manager.service"||unit=="lightdm.service"||unit=="gdm.service"||unit=="sddm.service"||unit=="ssh.service"||unit=="sshd.service"||unit=="getty@.service"||unit.rfind("getty@",0)==0||unit.rfind("user@",0)==0||unit=="apparmor.service"||unit=="ufw.service"||unit=="firewalld.service";
        if(critical&&a!=Operation::StartSystemService)return {};
        return Command{"/usr/bin/pkexec",{"/usr/bin/systemctl","--system","--no-ask-password","--no-pager",a==Operation::StartSystemService?"start":a==Operation::StopSystemService?"stop":"restart",unit},true};
    }
    if(a==Operation::OfflineInfo){if(!unit.empty()&&!offlinePath(unit))return {};return Command{"/usr/bin/busctl",{"--system","--json=short","--timeout=3s","--allow-interactive-authorization=no","call","org.freedesktop.UDisks2","/org/freedesktop/UDisks2","org.freedesktop.DBus.ObjectManager","GetManagedObjects"},false};}
    if(a==Operation::OfflineCheck||a==Operation::OfflineRepair){if(!offlineObject(unit)||(a==Operation::OfflineRepair&&unit.rfind("/org/freedesktop/UDisks2/block_devices/loop",0)==0))return {};return Command{"/usr/bin/gdbus",{"call","--system","--dest","org.freedesktop.UDisks2","--object-path",unit,"--method",a==Operation::OfflineCheck?"org.freedesktop.UDisks2.Filesystem.Check":"org.freedesktop.UDisks2.Filesystem.Repair","--timeout","1800","{}"},false};}
    if(a==Operation::ApplyUpgrade||a==Operation::ApplyRepair){if(!validPlanToken(unit))return {};return Command{"/usr/bin/pkexec",{"/usr/bin/syspulse-native-package-helper",a==Operation::ApplyUpgrade?"upgrade":"repair",unit},true};}
    if(a==Operation::InstallNativeUpdate){if(!validPlanToken(unit))return {};return Command{"/usr/bin/pkexec",{"/usr/bin/syspulse-native-update-helper",unit},true};}
    if(!unit.empty())return {};
    switch(a){
    case Operation::CompositorStatus:return Command{"/usr/bin/xfconf-query",{"-c","xfwm4","-p","/general/use_compositing"},false};
    case Operation::CompositorEnable:return Command{"/usr/bin/xfconf-query",{"-c","xfwm4","-p","/general/use_compositing","-s","true"},false};
    case Operation::CompositorDisable:return Command{"/usr/bin/xfconf-query",{"-c","xfwm4","-p","/general/use_compositing","-s","false"},false};
    case Operation::TrimTimerStatus:return Command{"/usr/bin/systemctl",{"--system","--no-pager","show","fstrim.timer","--property=LoadState,UnitFileState,ActiveState,NextElapseUSecRealtime"},false};
    case Operation::TrimTimerEnable:return Command{"/usr/bin/pkexec",{"/usr/bin/systemctl","--system","--no-ask-password","enable","--now","fstrim.timer"},true};
    case Operation::TrimTimerDisable:return Command{"/usr/bin/pkexec",{"/usr/bin/systemctl","--system","--no-ask-password","disable","--now","fstrim.timer"},true};
    case Operation::VerifyPackageRecovery:return Command{"/usr/bin/pkexec",{"/usr/bin/syspulse-native-admin-session","--package-recovery-health"},true};
    case Operation::CreateSystemSnapshot:return Command{"/usr/bin/pkexec",{"/usr/bin/syspulse-native-admin-session","--create-system-snapshot"},true};
    case Operation::ProtectedRootScan:return Command{"/usr/bin/pkexec",{"/usr/bin/syspulse-native-admin-session","--protected-root-scan"},true};
    case Operation::OfflineInventory:return Command{"/usr/bin/lsblk",{"--json","--list","--bytes","--output","PATH,UUID,FSTYPE,MAJ:MIN,TYPE,RO,MOUNTPOINTS,SIZE"},false};
    case Operation::ListFailedUserServices:case Operation::ListFailedSystemServices:return Command{"/usr/bin/systemctl",{a==Operation::ListFailedSystemServices?"--system":"--user","--no-ask-password","--no-pager","--plain","--no-legend","list-units","--type=service","--state=failed"},false};
    case Operation::ListSystemServices:return Command{"/usr/bin/systemctl",{"--system","--no-pager","--plain","--no-legend","list-units","--type=service","--all"},false};
    case Operation::NetworkStatus:return Command{"/usr/bin/ip",{"-brief","address","show"},false};
    case Operation::NetworkRoutes:return Command{"/usr/bin/ip",{"route","show"},false};
    case Operation::SocketStatus:return Command{"/usr/bin/ss",{"-lntu"},false};
    case Operation::WifiStatus:return Command{"/usr/bin/nmcli",{"radio","wifi"},false};
    case Operation::WifiEnable:return Command{"/usr/bin/nmcli",{"radio","wifi","on"},false};
    case Operation::WifiDisable:return Command{"/usr/bin/nmcli",{"radio","wifi","off"},false};
    case Operation::PowerStatus:return Command{"/usr/bin/powerprofilesctl",{"get"},false};
    case Operation::PowerBalanced:return Command{"/usr/bin/powerprofilesctl",{"set","balanced"},false};
    case Operation::PowerSaver:return Command{"/usr/bin/powerprofilesctl",{"set","power-saver"},false};
    case Operation::PowerPerformance:return Command{"/usr/bin/powerprofilesctl",{"set","performance"},false};
    case Operation::DiagnoseJournal:return Command{"/usr/bin/journalctl",{"--no-pager","-b","-p","warning","-n","100","-o","json","--output-fields=MESSAGE,PRIORITY,__CURSOR"},false};
    case Operation::JournalErrors:return Command{"/usr/bin/journalctl",{"--no-pager","-b","-p","err","-n","100","-o","short-iso"},false};
    case Operation::KernelErrors:return Command{"/usr/bin/journalctl",{"--no-pager","-k","-b","-p","warning","-n","100","-o","short-iso"},false};
    case Operation::FirewallStatus:return Command{"/usr/bin/pkexec",{"/usr/sbin/ufw","status","verbose"},true};
    case Operation::BootTiming:return Command{"/usr/bin/systemd-analyze",{"time"},false};
    case Operation::TimerStatus:return Command{"/usr/bin/systemctl",{"--system","--no-pager","--plain","list-timers","--all"},false};
    case Operation::CheckPackages:return Command{"/usr/bin/pkexec",{"/usr/bin/apt-get","check"},true};
    case Operation::ConfigurePackages:return Command{"/usr/bin/pkexec",{"/usr/bin/dpkg","--configure","-a"},true};
    case Operation::PreviewUpgrade:return Command{"/usr/bin/pkexec",{"/usr/bin/apt-get","-s","--no-remove","upgrade"},true};
    case Operation::PreviewRepair:return Command{"/usr/bin/pkexec",{"/usr/bin/apt-get","-s","--no-remove","--fix-broken","install"},true};
    case Operation::DiskInventory:return Command{"/usr/bin/lsblk",{"--json","--list","--bytes","--output","NAME,TYPE,SIZE,FSTYPE,ROTA,DISC-GRAN"},false};
    case Operation::FailedServices:return Command{"/usr/bin/systemctl",{"--system","--no-pager","--plain","--failed","--type=service"},false};
    case Operation::PreviewTrim:return Command{"/usr/bin/pkexec",{"/usr/sbin/fstrim","--dry-run","--verbose","/"},true};
    case Operation::TrimRoot:return Command{"/usr/bin/pkexec",{"/usr/sbin/fstrim","--verbose","/"},true};
    case Operation::EnableCompression:return Command{"/usr/bin/pkexec",{"/usr/bin/syspulse-native-memory-helper","enable"},true};
    case Operation::DisableCompression:return Command{"/usr/bin/pkexec",{"/usr/bin/syspulse-native-memory-helper","disable"},true};
    case Operation::Audit:return Command{"/usr/bin/dpkg",{"--audit"},false};case Operation::PreviewClean:return Command{"/usr/bin/pkexec",{"/usr/bin/apt-get","-s","autoclean"},true};case Operation::Refresh:return Command{"/usr/bin/pkexec",{"/usr/bin/apt-get","update"},true};case Operation::Clean:return Command{"/usr/bin/pkexec",{"/usr/bin/apt-get","autoclean"},true};case Operation::ListServices:return Command{"/usr/bin/systemctl",{"--user","--no-pager","--plain","--no-legend","list-units","--type=service","--all"},false};default:return {};}}
bool routineStateMatches(Operation requested,const Result& result){
    if(result.code!=0||result.truncated||result.output.size()>4096)return false;
    if(requested==Operation::CompositorEnable)return result.output=="true\n"||result.output=="true";
    if(requested==Operation::CompositorDisable)return result.output=="false\n"||result.output=="false";
    if(requested!=Operation::TrimTimerEnable&&requested!=Operation::TrimTimerDisable)return false;
    std::istringstream in(result.output);std::string row,load,unit,active;std::set<std::string> seen;
    while(std::getline(in,row)){
        const auto pos=row.find('=');if(pos==row.npos)return false;
        const auto key=row.substr(0,pos),value=row.substr(pos+1);if(!seen.insert(key).second)return false;
        if(key=="LoadState")load=value;else if(key=="UnitFileState")unit=value;else if(key=="ActiveState")active=value;else if(key!="NextElapseUSecRealtime")return false;
    }
    return load=="loaded"&&(requested==Operation::TrimTimerEnable?unit=="enabled"&&active=="active":unit=="disabled"&&active=="inactive");
}
std::optional<std::vector<std::string>> serviceEvidenceArguments(bool system,const std::string& unit,bool journal){
    if(!unitOk(unit))return {};
    const std::string scope=system?"--system":"--user";
    if(journal)return std::vector<std::string>{"/usr/bin/journalctl",scope,"--no-pager","--since=7 days ago","-n","80","-o","short-iso",std::string(system?"--unit=":"--user-unit=")+unit};
    return std::vector<std::string>{"/usr/bin/systemctl",scope,"--no-ask-password","--no-pager","show","--property=Id,LoadState,ActiveState,SubState,Result,UnitFileState,ExecMainCode,ExecMainStatus,NRestarts",unit};
}
std::string selectedServiceEvidence(bool system,const std::string& unit){
    const auto state=serviceEvidenceArguments(system,unit,false),logs=serviceEvidenceArguments(system,unit,true);
    if(!state||!logs)return "Service evidence refused: invalid unit. No changes.\n";
    std::string out="SysPulse selected service evidence (local only; no changes)\nScope: "+std::string(system?"system ":"user ")+unit+"\n";
    for(const auto* args:{&*state,&*logs}){
        out+=args==&*logs?"\nJournal: last 7 days, up to 80 entries; may contain private data.\n":"\nCurrent service state and exit status\n";
        const auto data=captureDiagnosticInspection(*args,!system);
        if(!data){out+="Unavailable, failed or capped; not proof of health.\n";continue;}
        if(data->empty()){out+="No visible records; coverage may be limited.\n";continue;}
        constexpr std::size_t cap=24000;
        for(unsigned char ch:std::string_view(*data).substr(0,cap))out+=ch=='\n'||ch=='\t'||(ch>=32&&ch<127)?static_cast<char>(ch):'?';
        if(data->size()>cap)out+="\nDisplay capped; evidence incomplete.\n";
        out+='\n';
    }
    out+="Review failure before Start/Restart. Command success is not symptom resolution. No automatic disable or restart.\n";
    return out;
}
bool serviceMutation(Operation op) noexcept {
    switch(op){case Operation::StartService:case Operation::StopService:case Operation::RestartUserService:case Operation::StartSystemService:case Operation::StopSystemService:case Operation::RestartSystemService:return true;default:return false;}
}
bool needsPostCheck(Operation op) noexcept {
    return serviceMutation(op)||op==Operation::ConfigurePackages||op==Operation::ApplyRepair||op==Operation::ApplyUpgrade||op==Operation::WifiEnable||op==Operation::WifiDisable||op==Operation::PowerBalanced||op==Operation::PowerSaver||op==Operation::PowerPerformance||op==Operation::EnableCompression||op==Operation::DisableCompression;
}
bool serviceStateMatches(Operation op,const std::string& unit,const std::string& output){
    if(!serviceMutation(op)||!unitOk(unit)||output.size()>4096)return false;
    std::istringstream in(output);std::string line,id,load,active,result;std::set<std::string> keys;
    while(std::getline(in,line)){const auto pos=line.find('=');if(pos==line.npos)return false;auto key=line.substr(0,pos),value=line.substr(pos+1);if(!keys.insert(key).second)return false;
        if(key=="Id")id=value;else if(key=="LoadState")load=value;else if(key=="ActiveState")active=value;else if(key=="Result")result=value;else return false;}
    const bool stop=op==Operation::StopService||op==Operation::StopSystemService;
    return id==unit&&load=="loaded"&&result=="success"&&active==(stop?"inactive":"active");
}
std::string verifyMaintenanceOutcome(Operation op,const std::string& unit){
    if(!needsPostCheck(op)||(serviceMutation(op)?!unitOk(unit):!unit.empty()))return "Verification refused: invalid scope. No retry.";
    bool verified=false;std::string scope;
    if(serviceMutation(op)){
        const bool system=op==Operation::StartSystemService||op==Operation::StopSystemService||op==Operation::RestartSystemService;
        auto actual=captureDiagnosticInspection({"/usr/bin/systemctl",system?"--system":"--user","--no-ask-password","--no-pager","show","--property=Id,LoadState,ActiveState,Result",unit},!system);
        verified=actual&&serviceStateMatches(op,unit,*actual);scope=std::string(system?"System":"User")+" service "+unit+" state";
    }else if(op==Operation::ConfigurePackages||op==Operation::ApplyRepair||op==Operation::ApplyUpgrade){
        const auto audit=captureDiagnosticInspection({"/usr/bin/dpkg","--audit"});
        const auto deps=captureDiagnosticInspection({"/usr/bin/apt-get","-s","-o","Debug::NoLocking=true","check"});
        verified=audit&&audit->empty()&&deps.has_value();scope="Package audit and dependency consistency";
    }else if(op==Operation::EnableCompression||op==Operation::DisableCompression){
        const auto state=compressionEvidence().state;verified=state==(op==Operation::EnableCompression?ZswapState::Enabled:ZswapState::Disabled);scope="Runtime zswap state";
    }else if(op==Operation::WifiEnable||op==Operation::WifiDisable){
        const auto actual=captureDiagnosticInspection({"/usr/bin/nmcli","radio","wifi"},true);verified=actual&&*actual==(op==Operation::WifiEnable?"enabled\n":"disabled\n");scope="Wi-Fi radio state (not connectivity)";
    }else{
        const auto actual=captureDiagnosticInspection({"/usr/bin/powerprofilesctl","get"},true);const std::string expected=op==Operation::PowerBalanced?"balanced\n":op==Operation::PowerSaver?"power-saver\n":"performance\n";verified=actual&&*actual==expected;scope="Power profile state (not performance benefit)";
    }
    const std::string message=scope+(verified?": verified by independent read-back.":": NOT verified; inspect the current state. No automatic retry.");
    const auto receipt=savePrivateRepairReceipt("SysPulse maintenance outcome (not symptom acceptance)\n"+message+"\n");
    return message+(receipt.published&&receipt.durable?" Private outcome saved.":" Outcome receipt not durable.");
}
std::vector<Service> parseServices(const std::string& text){std::vector<Service> out;if(text.size()>65536)return out;std::istringstream in(text);std::string line;std::set<std::string> seen;while(std::getline(in,line)){std::istringstream r(line);std::string name,load,active,sub;if(!(r>>name>>load>>active>>sub)||!unitOk(name)||load!="loaded")continue;if(!seen.insert(name).second||out.size()>=256)return {};if(active=="active"||active=="inactive"||active=="failed"||active=="activating"||active=="deactivating")out.push_back({name,active});}return out;}
Job::Job()=default;
Job::~Job(){
    if(adminJob_.valid())adminJob_.wait();
#if defined(__linux__)
if(fd_>=0)close(fd_);
if(pid_>0){int status;waitpid(pid_,&status,WNOHANG);}
#endif
}
namespace {
bool ordinaryRequired(const Command& c){
    if(c.admin||c.exe=="/usr/bin/gdbus"||c.exe=="/usr/bin/busctl"||c.exe=="/usr/bin/xfconf-query")return true;
    if(c.exe=="/usr/bin/systemctl"&&c.args.size()>=5&&c.args.front()=="--user"&&(c.args[3]=="start"||c.args[3]=="stop"||c.args[3]=="restart"))return true;
    if(c.exe=="/usr/bin/nmcli"&&c.args.size()==3)return true;
    if(c.exe=="/usr/bin/powerprofilesctl"&&c.args.size()==2&&c.args.front()=="set")return true;
    return false;
}
bool permitted(const Command& c){
    const auto match=[&](const std::optional<Command>& a){return a&&a->exe==c.exe&&a->args==c.args&&a->admin==c.admin;};
    for(auto op:{Operation::Audit,Operation::PreviewClean,Operation::Refresh,Operation::Clean,Operation::ListServices,Operation::CheckPackages,Operation::ConfigurePackages,Operation::PreviewUpgrade,Operation::ApplyUpgrade,Operation::PreviewRepair,Operation::ApplyRepair,Operation::DiskInventory,Operation::FailedServices,Operation::PreviewTrim,Operation::TrimRoot,Operation::EnableCompression,Operation::DisableCompression,Operation::ListSystemServices,Operation::NetworkStatus,Operation::NetworkRoutes,Operation::SocketStatus,Operation::WifiStatus,Operation::WifiEnable,Operation::WifiDisable,Operation::PowerStatus,Operation::PowerBalanced,Operation::PowerSaver,Operation::PowerPerformance,Operation::JournalErrors,Operation::KernelErrors,Operation::DiagnoseJournal,Operation::FirewallStatus,Operation::TimerStatus,Operation::BootTiming,Operation::CompositorStatus,Operation::CompositorEnable,Operation::CompositorDisable,Operation::TrimTimerStatus,Operation::TrimTimerEnable,Operation::TrimTimerDisable,Operation::OfflineInventory,Operation::OfflineInfo,Operation::ListFailedUserServices,Operation::ListFailedSystemServices})if(match(commandFor(op)))return true;
    if(c.args.size()==11&&(match(commandFor(Operation::OfflineCheck,c.args[5]))||match(commandFor(Operation::OfflineRepair,c.args[5]))))return true;
    return !c.args.empty()&&(match(commandFor(Operation::OfflineInfo,c.args.back()))||match(commandFor(Operation::StartService,c.args.back()))||match(commandFor(Operation::StopService,c.args.back()))||match(commandFor(Operation::RestartUserService,c.args.back()))||match(commandFor(Operation::StartSystemService,c.args.back()))||match(commandFor(Operation::StopSystemService,c.args.back()))||match(commandFor(Operation::RestartSystemService,c.args.back()))||match(commandFor(Operation::ApplyUpgrade,c.args.back()))||match(commandFor(Operation::ApplyRepair,c.args.back())));
}
}
bool Job::lockAdmin(){
#if defined(__linux__)
    return !active()&&!adminFault_&&(!admin_||admin_->lock());
#else
    return false;
#endif
}
std::string Job::adminStatus()const{
#if defined(__linux__)
    if(adminJob_.valid())return "Admin: working";
    if(adminFault_)return "Admin: inspect outcome";
    if(admin_&&admin_->uncertain())return "Admin: inspect outcome";
    if(admin_&&admin_->connected())return "Admin: session / Ctrl+L locks";
#endif
    return "Admin: locked";
}
bool Job::start(const Command& c){
#if defined(__linux__)
    if(c.admin){if(active()||adminFault_||getuid()==0||getuid()!=geteuid())return false;auto request=adminRequestFor(c);if(!request)return false;if(storageSensitive(request->operation)&&storageMaintenanceHold())return false;if(!admin_)admin_=std::make_unique<AdminSession>();try{adminJob_=std::async(std::launch::async,[this,request]{return admin_->execute(*request);});}catch(...){return false;}return true;}
    // In-place filesystem repair cannot be authorized by an OS-only snapshot.
    if(c.exe=="/usr/bin/gdbus"&&std::find(c.args.begin(),c.args.end(),"org.freedesktop.UDisks2.Filesystem.Repair")!=c.args.end())return false;
    if(active()||!permitted(c)||c.exe.rfind("/usr/bin/",0)!=0||!adminTrustedExecutable(c.exe)||c.args.size()>16||(ordinaryRequired(c)&&(!getuid()||getuid()!=geteuid())))return false;
    if(c.exe=="/usr/bin/systemctl"&&c.args.size()==5&&c.args.front()=="--user"&&(c.args[3]=="start"||c.args[3]=="stop"||c.args[3]=="restart")&&storageMaintenanceHold())return false;
    for(auto op:{Operation::CompositorEnable,Operation::CompositorDisable,Operation::PowerBalanced,Operation::PowerSaver,Operation::PowerPerformance}){auto known=commandFor(op);if(known&&known->exe==c.exe&&known->args==c.args&&(storageMaintenanceHold()||((op==Operation::CompositorEnable||op==Operation::CompositorDisable)&&!desktopBooleanRecoveryClear())))return false;}
    for(const auto& a:c.args)if(a.size()>256||a.find('\0')!=a.npos)return false;
    const auto child=spawnCaptured(c.exe,c.args,true);if(!child)return false;
    pid_=child->pid;fd_=child->fd;exited_=false;result_={};return true;
#else
    (void)c;return false;
#endif
}
std::optional<Result> Job::poll(){
#if defined(__linux__)
    if(adminJob_.valid()){if(adminJob_.wait_for(std::chrono::seconds(0))!=std::future_status::ready)return {};try{return adminJob_.get();}catch(...){adminFault_=true;admin_.reset();return Result{125,false,"Administrator worker interrupted. Inspect system state and restart SysPulse before retrying."};}}
    if(!active())return {};
    std::array<char,4096> b{};for(unsigned i=0;i<16&&fd_>=0;++i){auto n=read(fd_,b.data(),b.size());if(n>0){auto take=std::min<std::size_t>(65536-result_.output.size(),static_cast<std::size_t>(n));result_.output.append(b.data(),take);if(take<static_cast<std::size_t>(n))result_.truncated=true;}else if(n==0){close(fd_);fd_=-1;}else if(errno!=EAGAIN&&errno!=EINTR){close(fd_);fd_=-1;result_.truncated=true;}else break;}
    if(!exited_){int status{};auto r=waitpid(pid_,&status,WNOHANG);if(r==pid_){exited_=true;result_.code=WIFEXITED(status)?WEXITSTATUS(status):-1;}else if(r<0&&errno!=EINTR){exited_=true;result_.code=-1;result_.truncated=true;}}
    if(exited_&&fd_<0){pid_=-1;return result_;}
#endif
    return {};
}
}
