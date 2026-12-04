// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/whole_system.hpp"
#include "syspulse/native/recovery_evidence.hpp"
#include "syspulse/native/autonomous_repair.hpp"
#include "syspulse/native/intelligent_diagnosis.hpp"
#include "syspulse/native/archive_admission.hpp"
#include "syspulse/native/storage_recovery.hpp"
#include "syspulse/native/hardware_evidence.hpp"
#include "syspulse/native/health.hpp"
#include "syspulse/native/kernel_evidence.hpp"
#include "syspulse/native/mount_health.hpp"
#include "syspulse/native/device_health.hpp"
#include "syspulse/native/diagnostics.hpp"
#include <filesystem>
#include <sstream>
#include <array>
#include <algorithm>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cerrno>
namespace syspulse::native {
namespace {
std::optional<std::string> readBounded(const char* path){int fd=open(path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);if(fd<0)return {};struct stat st{};std::string s;std::array<char,4096> b{};bool ok=fstat(fd,&st)==0&&S_ISREG(st.st_mode);while(ok){auto n=read(fd,b.data(),b.size());if(n<0&&errno==EINTR)continue;if(n<0||s.size()+static_cast<std::size_t>(n)>65536){ok=false;break;}if(!n)break;s.append(b.data(),static_cast<std::size_t>(n));}close(fd);if(!ok||s.find('\0')!=s.npos)return {};return s;}
std::optional<unsigned> countClass(const char* path,const std::function<bool(std::string_view)>& match){std::error_code ec;std::filesystem::directory_iterator it(path,ec),end;if(ec)return {};unsigned n=0,scanned=0;for(;!ec&&it!=end;it.increment(ec)){if(++scanned>512)return {};if(match(it->path().filename().string()))++n;}if(ec)return {};return n;}
bool digits(std::string_view v){return !v.empty()&&std::all_of(v.begin(),v.end(),[](char c){return c>='0'&&c<='9';});}
bool prefixDigits(std::string_view s,std::string_view prefix){return s.rfind(prefix,0)==0&&digits(s.substr(prefix.size()));}
std::optional<bool> nonempty(std::optional<std::string> r){if(!r)return {};return r->find_first_not_of(" \t\r\n")!=r->npos;}
std::optional<bool> failure(bool available,bool partial,unsigned n){if(n)return true;if(!available||partial)return {};return false;}
const char* state(std::optional<bool> issue){return !issue?"UNKNOWN":*issue?"REVIEW":"NO FLAG IN SAMPLE";}
std::string count(std::optional<unsigned> n){return n?std::to_string(*n):"unknown";}
bool ordinary(){return getuid()!=0&&getuid()==geteuid()&&getgid()==getegid();}
// Limit interactive input; overflow and EOF never authorize an action.
std::optional<std::string> boundedAnswer(std::istream& in){std::string s;for(unsigned i=0;i<32;++i){const int c=in.get();if(c==EOF||c==0)return {};if(c=='\n')return s;s.push_back(static_cast<char>(c));}return {};}
bool exact(std::istream& in,std::string_view word){auto s=boundedAnswer(in);return s&&*s==word;}
}
std::optional<unsigned> repairDriverClass(std::string_view raw){
    if(!raw.empty()&&raw.back()=='\n')raw.remove_suffix(1);
    if(raw.size()!=8||raw.substr(0,2)!="0x")return {};
    unsigned value=0;for(char c:raw.substr(2)){unsigned v;if(c>='0'&&c<='9')v=static_cast<unsigned>(c-'0');else if(c>='a'&&c<='f')v=static_cast<unsigned>(c-'a'+10);else if(c>='A'&&c<='F')v=static_cast<unsigned>(c-'A'+10);else return {};value=(value<<4)|v;}
    unsigned base=value>>16,sub=(value>>8)&255;
    if(base==1)return 0; // storage
    if(base==2)return 1; // network
    if(base==3)return 2; // graphics
    if(base==4)return 3; // multimedia/audio
    if(base==12&&sub==3)return 4; // USB controllers
    if(base==9)return 5; // input controllers
    return 6; // unrelated or non-repairable here
}
namespace {
std::string driverCoverage(){std::array<unsigned,6> bound{},unbound{},unknown{};std::error_code ec;unsigned seen=0;bool partial=false;
    std::filesystem::directory_iterator it("/sys/bus/pci/devices",ec),end;if(ec)return "PCI driver binding evidence unavailable. No driver mutation.\n";
    for(;!ec&&it!=end;it.increment(ec)){if(++seen>512){partial=true;break;}auto raw=readBounded((it->path()/"class").c_str());auto kind=raw?repairDriverClass(*raw):std::nullopt;if(!kind){partial=true;continue;}if(*kind>=bound.size())continue;
        std::error_code error;auto status=std::filesystem::symlink_status(it->path()/"driver",error);if(status.type()==std::filesystem::file_type::not_found&&(!error||error==std::errc::no_such_file_or_directory)){++unbound[*kind];continue;}if(error||!std::filesystem::is_symlink(status)){++unknown[*kind];continue;}
        auto driver=std::filesystem::canonical(it->path()/"driver",error);if(error||driver.string().rfind("/sys/bus/pci/drivers/",0)!=0){++unknown[*kind];continue;}++bound[*kind];}
    constexpr const char* names[]={"storage","network","graphics","audio","USB controller","input controller"};std::ostringstream o;o<<"PCI driver binding sample"<<(partial||ec?" (partial)":"")<<": ";for(unsigned i=0;i<bound.size();++i)o<<names[i]<<" "<<bound[i]<<" bound/"<<unbound[i]<<" unbound/"<<unknown[i]<<" unknown; ";o<<"Unbound may be intentional; verify device, firmware and supported kernel before changing drivers. No automatic unbind, reload or blacklist.\n";return o.str();}
}
InputInventory parseInputInventory(std::string_view data){InputInventory e;if(data.size()>65536||data.find('\0')!=data.npos){e.partial=true;return e;}unsigned rows=0;while(!data.empty()){auto p=data.find('\n');auto line=data.substr(0,p);data=p==data.npos?std::string_view{}:data.substr(p+1);if(++rows>4096){e.partial=true;break;}if(line.rfind("H: Handlers=",0)!=0)continue;std::istringstream tokens{std::string(line.substr(12))};std::string t;bool k=false,m=false,event=false;while(tokens>>t){k|=t=="kbd";m|=prefixDigits(t,"mouse");event|=prefixDigits(t,"event");}if(!event)continue;e.events++;if(k)e.keyboards++;if(m)e.pointers++;}return e;}
std::string systemCoverageReport(const SystemCoverageEvidence& e){std::ostringstream o;o<<"WHOLE-SYSTEM TRIAGE (bounded evidence; absence of flags is not proof of health)\n";
    o<<"Storage safety: "<<(e.storageHold?"HOLD - protect data; no repair writes":e.storageKnown?"no hold from this check; SMART and offline validation still needed":"UNKNOWN - no autonomous writes")<<"; block inventory "<<count(e.disks)<<". HDD/SSD/NVMe: use reviewed SMART, verify backup and offline checks.\n";
    o<<"Root capacity: "<<state(e.rootSpaceLow)<<" space; "<<state(e.rootInodesLow)<<" inodes; "<<state(e.rootReadOnly)<<" read-only root. Storage journal: I/O "<<state(e.storageIo)<<", filesystem "<<state(e.filesystemFault)<<", disk-health "<<state(e.diskHealthFault)<<".\n";
    o<<"Boot/startup: "<<(e.bootTiming&&*e.bootTiming?"timing available":"UNKNOWN")<<"; firmware/bootloader and pre-OS failures require recovery environment.\n";
    o<<"System services: "<<state(e.failedSystemUnits)<<"; user services: "<<state(e.failedUserUnits)<<". Inspect exact dependency and logs before restart.\n";
    o<<"Packages: "<<state(e.packageProblems)<<"; review no-removal simulation before repair.\n";
    o<<"CPU/RAM: "<<state(e.memoryPressure)<<" memory pressure; OOM journal "<<state(e.oom)<<"; offline RAM and sustained CPU tests separate.\n";
    o<<"Cooling: "<<state(e.thermalWarning)<<"; fan/cooling hardware requires physical check.\n";
    o<<"Keyboard handler rows "<<count(e.inputKeyboards)<<"; mouse/pointer handler rows "<<count(e.inputPointers)<<"; not physical-device counts or proof of function. Test external input and actual events.\n";
    o<<"Graphics: "<<count(e.graphics)<<" DRM card rows; journal "<<state(e.graphicsError)<<". Check driver, display and compositor separately.\n";
    o<<"Audio: "<<count(e.audio)<<" ALSA card rows; playback, capture, routing and Bluetooth require live tests.\n";
    o<<"Power: "<<count(e.batteries)<<" battery-class rows (absence may be normal); inspect charge, capacity, AC and suspend.\n";
    o<<"USB: "<<count(e.usb)<<" enumerated USB device rows; controller, cable and power faults require targeted tests.\n";
    o<<"Network: "<<count(e.network)<<" non-loopback interface rows; journal "<<state(e.networkError)<<"; cumulative error/drop counters "<<state(e.networkCounters)<<". Test link, addressing, DNS and reachability separately.\n";
    o<<"Kernel: "<<state(e.kernelError)<<"; authentication/security: "<<state(e.authError)<<"; application crash: "<<state(e.appCrash)<<". No security weakening or arbitrary command execution.\n";
    o<<"Repair routing: existing native Pointer / GTK trials are reversible after exact review. CLI --maintenance-cycle system|pointer|theme|keyboard-slow|keyboard-bounce|keyboard-sticky|graphics-compositor connects diagnosis, backup, reviewed repair and guarded recovery; other issues use reviewed System tools, SMART and recovery routes or escalation. AI output is evidence only.\n";return o.str();}
std::string wholeSystemCoverage(){if(!ordinary())return "Whole-system triage requires an ordinary account.\n";SystemCoverageEvidence e;auto storage=collectStorageRecovery();e.storageKnown=storage.complete;e.storageHold=storageMutationHold(storage)||storagePersistentHold();
    e.disks=countClass("/sys/block",[](auto s){return s.rfind("loop",0)!=0&&s.rfind("ram",0)!=0&&s.rfind("zram",0)!=0;});
    if(auto raw=readBounded("/proc/bus/input/devices")){auto v=parseInputInventory(*raw);if(!v.partial&&v.events){e.inputKeyboards=v.keyboards;e.inputPointers=v.pointers;}}
    e.graphics=countClass("/sys/class/drm",[](auto s){return prefixDigits(s,"card");});e.audio=countClass("/sys/class/sound",[](auto s){return prefixDigits(s,"card");});
    // BAT* is a naming convention, not a reliable battery type; inspect type instead.
    {std::error_code ec;std::filesystem::directory_iterator i("/sys/class/power_supply",ec),end;unsigned n=0,seen=0;bool ok=!ec;for(;ok&&i!=end;i.increment(ec)){if(ec||++seen>64){ok=false;break;}auto type=readBounded((i->path()/"type").c_str());if(!type){ok=false;break;}if(*type=="Battery\n"||*type=="Battery")++n;}if(ok&&!ec)e.batteries=n;}
    e.usb=countClass("/sys/bus/usb/devices",[](auto s){return s.find(':')==s.npos;});e.network=countClass("/sys/class/net",[](auto s){return s!="lo";});
    e.bootTiming=nonempty(captureDiagnosticInspection({"/usr/bin/systemd-analyze","time"}));
    e.failedSystemUnits=nonempty(captureDiagnosticInspection({"/usr/bin/systemctl","--failed","--no-legend","--no-pager","--plain"}));
    e.failedUserUnits=nonempty(captureDiagnosticInspection({"/usr/bin/systemctl","--user","--failed","--no-legend","--no-pager","--plain"},true));
    e.packageProblems=nonempty(captureDiagnosticInspection({"/usr/bin/dpkg","--audit"}));
    auto h=collectHealth();if(triage::valid(h.rootBytes))e.rootSpaceLow=triage::availablePercent(*h.rootBytes)<=10;auto k=collectKernelEvidence();if(triage::valid(k.rootInodes))e.rootInodesLow=triage::availablePercent(*k.rootInodes)<=10;auto mount=collectMountHealth();if(mount.available&&mount.rootSeen&&!mount.partial)e.rootReadOnly=mount.rootReadOnly;if(mount.rootReadOnly)e.storageHold=true;auto net=collectNetworkHealth();if(net&&net->interfaces)e.networkCounters=net->rxErrors||net->txErrors||net->rxDrops||net->txDrops;
    if(h.memory&&h.memory->totalKiB&&h.memory->availableKiB<=h.memory->totalKiB)e.memoryPressure=100.0L*h.memory->availableKiB/h.memory->totalKiB<15;
    auto t=collectThermalEvidence();if(t.warning||t.critical)e.thermalWarning=true;else if(t.readings&&t.withLimits&&!t.incomplete)e.thermalWarning=false;
    auto raw=captureDiagnosticInspection({"/usr/bin/journalctl","--no-pager","--since=48 hours ago","-p","0..4","-n","200","-o","json","--output-fields=MESSAGE,PRIORITY,__CURSOR"});auto j=diagnoseJournal(raw.value_or(""),raw.has_value(),false);e.storageIo=failure(j.available,j.partial,j.counts[0]);e.filesystemFault=failure(j.available,j.partial,j.counts[1]);e.diskHealthFault=failure(j.available,j.partial,j.counts[2]);e.oom=failure(j.available,j.partial,j.counts[3]);if(e.storageIo.value_or(false)||e.filesystemFault.value_or(false)||e.diskHealthFault.value_or(false))e.storageHold=true;e.graphicsError=failure(j.available,j.partial,j.counts[5]);e.kernelError=failure(j.available,j.partial,j.counts[7]);e.networkError=failure(j.available,j.partial,j.counts[10]);e.authError=failure(j.available,j.partial,j.counts[11]);e.appCrash=failure(j.available,j.partial,j.counts[12]);
    auto report=systemCoverageReport(e)+driverCoverage()+recoveryEvidenceReport();report+="XFCE keyboard accessibility (may be intentional): ";for(unsigned i=0;i<3;++i){auto v=readKeyboardSetting(i);report+=std::string(i==0?"SlowKeys ":i==1?"; BounceKeys ":"; StickyKeys ")+(v?(*v?"enabled":"disabled"):"unknown");}auto graphics=readKeyboardSetting(3);report+=". XFCE compositor: "+std::string(graphics?(*graphics?"enabled":"disabled"):"unknown")+". Never change assistive or graphics settings without specific symptom review.\n";return report+autonomousRepairPlanReport();}
int runGuardedTrial(std::istream& in,std::ostream& out,const GuardedTrialServices& s){try{if(!s.storageSafe()){out<<"Storage unsafe or unknown; no writes.\n";return 1;}out<<"Type APPLY to authorize this exact trial AND its exact rollback if you report FAILED: "<<std::flush;if(!exact(in,"APPLY")){out<<"Cancelled; no changes.\n";return 1;}if(!s.storageSafe()){out<<"Storage state changed; no writes.\n";return 1;}if(!s.applyVerifiedDurable()){out<<"Trial not durably verified. Stop; inspect recovery journal. No retry.\n";return 1;}out<<"Setting verified, not symptom. Repeat the original test. Type KEEP if improved and you choose to retain, FAILED to restore, or anything else to leave recovery pending: "<<std::flush;
    auto answer=boundedAnswer(in);if(!answer){out<<"Recovery pending.\n";return 1;}std::string_view v(*answer);if(v!="KEEP"&&v!="FAILED"){out<<"Recovery pending.\n";return 1;}if(!s.storageSafe()){out<<"Storage hold; recovery pending.\n";return 1;}if(v=="FAILED"){bool ok=s.restoreExact();out<<(ok?"Original setting restored and verified; symptom unresolved.\n":"Restoration not verified; recovery pending. No retry.\n");return ok?3:1;}bool ok=s.retainExact();out<<(ok?"Setting retained; improvement is user-reported.\n":"Retention not verified; recovery pending.\n");return ok?0:1;
    }catch(...){out<<"Interrupted or unavailable; inspect live state and recovery journal before retrying.\n";return 1;}}
int runGuardedDesktopRepair(std::string_view symptom,std::istream& in,std::ostream& out){if(!ordinary()){out<<"Ordinary desktop account required.\n";return 2;}auto safe=autonomousStorageSafe;if(!safe()){out<<"Storage hold; no repair.\n";return 1;}if(symptom=="pointer"){auto r=reviewPointerRepair();out<<r.message<<'\n';if(!r.plan||r.reversal)return 1;auto p=*r.plan;PointerRepair rev{p.slot,p.after,p.before};out<<pointerRepairReview(p)<<'\n';return runGuardedTrial(in,out,{safe,[&]{auto a=executePointerRepair(p);out<<a.report;return a.state==PointerRepairState::Verified&&a.durableOutcome;},[&]{auto a=executePointerRepair(rev);out<<a.report;return a.state==PointerRepairState::Verified&&a.durableOutcome;},[&]{return keepPointerRepair(rev);}});}
    if(symptom=="theme"){auto r=reviewThemeRepair();out<<r.message<<'\n';if(!r.plan||r.reversal)return 1;auto p=*r.plan;ThemeRepair rev{p.after,p.before};out<<"GTK theme "<<p.before<<" -> "<<p.after<<'\n';return runGuardedTrial(in,out,{safe,[&]{auto a=executeThemeRepair(p);out<<a.report;return a.state==PointerRepairState::Verified&&a.durableOutcome;},[&]{auto a=executeThemeRepair(rev);out<<a.report;return a.state==PointerRepairState::Verified&&a.durableOutcome;},[&]{return keepThemeRepair(rev);}});}
    unsigned slot=symptom=="keyboard-slow"?0:symptom=="keyboard-bounce"?1:symptom=="keyboard-sticky"?2:symptom=="graphics-compositor"?3:4;if(slot<4){auto r=reviewKeyboardRepair(slot);out<<r.message<<'\n';if(!r.plan)return 1;auto p=*r.plan;out<<keyboardRepairReview(p)<<'\n';if(r.reversal){out<<"Type RESTORE to recover the original value, KEEP to retain the current disabled value, or cancel: "<<std::flush;auto answer=boundedAnswer(in);if(!answer||!safe())return 1;if(*answer=="RESTORE"){auto a=executeKeyboardRepair(p);out<<a.report;return a.state==PointerRepairState::Verified&&a.durableOutcome?0:1;}if(*answer=="KEEP")return keepKeyboardRepair(p)?0:1;return 1;}KeyboardRepair rev{slot,false,true};return runGuardedTrial(in,out,{safe,[&]{auto a=executeKeyboardRepair(p);out<<a.report;return a.state==PointerRepairState::Verified&&a.durableOutcome;},[&]{auto a=executeKeyboardRepair(rev);out<<a.report;return a.state==PointerRepairState::Verified&&a.durableOutcome;},[&]{return keepKeyboardRepair(rev);}});}
    out<<"No supported autonomous trial for this symptom. No changes.\n";return 2;}
}
