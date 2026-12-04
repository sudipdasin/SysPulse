// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/autonomous_repair.hpp"
#include "syspulse/native/archive_admission.hpp"
#include "syspulse/native/admin_session.hpp"
#include <array>
#include <algorithm>
#include <charconv>
#include <istream>
#include <ostream>
#include <sstream>
#include <openssl/sha.h>
#include "syspulse/native/apt_plan.hpp"
#include <unistd.h>
#include <type_traits>
#include <set>
#include <filesystem>
#include "syspulse/native/storage_recovery.hpp"
#include "syspulse/native/health.hpp"
#include "syspulse/native/kernel_evidence.hpp"
#include "syspulse/native/mount_health.hpp"
#include "syspulse/native/diagnostics.hpp"
namespace syspulse::native {
namespace {
constexpr std::array<const char*,repairServiceCount> units{"pipewire.service","pipewire-pulse.service","wireplumber.service","pulseaudio.service","systemd-resolved.service","bluetooth.service","NetworkManager.service","systemd-timesyncd.service","udisks2.service","cups.service"};
constexpr std::string_view properties="--property=Id,LoadState,ActiveState,SubState,Result,UnitFileState,FragmentPath,DropInPaths,InvocationID,Job,NeedDaemonReload,MainPID";
bool invocation(std::string_view s){return s.size()==32&&std::all_of(s.begin(),s.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');})&&s.find_first_not_of('0')!=s.npos;}
bool stock(unsigned slot,const AudioUnitState& s){return slot<units.size()&&s.id==units[slot]&&s.load=="loaded"&&(s.enabled=="enabled"||s.enabled=="enabled-runtime")&&s.dropins.empty()&&s.needReload=="no"&&(s.fragment==std::string(repairServiceSystem(slot)?"/usr/lib/systemd/system/":"/usr/lib/systemd/user/")+units[slot]||s.fragment==std::string(repairServiceSystem(slot)?"/lib/systemd/system/":"/lib/systemd/user/")+units[slot])&&(s.job.empty()||s.job=="0");}
bool running(unsigned slot,const AudioUnitState& s){return stock(slot,s)&&s.active=="active"&&s.sub=="running"&&s.result=="success"&&s.pid>0&&invocation(s.invocation);}
bool approve(std::istream& in){constexpr std::string_view expected="RECOVER\n";for(char c:expected)if(in.get()!=c)return false;return true;}
}
const char* audioRepairUnit(unsigned slot){return slot<units.size()?units[slot]:nullptr;}
bool repairServiceSystem(unsigned slot){return slot>=4&&slot<units.size();}
bool repairKernelEvidenceSafe(const std::optional<std::string>& priority,const std::optional<std::string>& visibility){
    if(!priority)return false;
    const auto& raw=priority->empty()?visibility:priority;
    if(!raw||raw->empty())return false;
    auto j=diagnoseJournal(*raw,true,false);return j.available&&!j.partial&&!j.counts[0]&&!j.counts[1]&&!j.counts[2];
}
bool autonomousStorageSafe(){
    if(getuid()!=geteuid()||getgid()!=getegid()||storageMaintenanceHold())return false;
    auto h=collectHealth();auto k=collectKernelEvidence();auto m=collectMountHealth();
    if(!triage::valid(h.rootBytes)||triage::availablePercent(*h.rootBytes)<=2||!triage::valid(k.rootInodes)||triage::availablePercent(*k.rootInodes)<=2||!m.available||m.partial||!m.rootSeen||m.rootReadOnly)return false;
    auto read=[](std::vector<std::string> args){return getuid()==0?captureUpdateInspection(std::move(args),4):captureDiagnosticInspection(std::move(args));};
    auto raw=read({"/usr/bin/journalctl","--no-pager","-k","-b","-p","0..4","-n","200","-o","json","--output-fields=MESSAGE,PRIORITY,__CURSOR"});
    std::optional<std::string> visible;
    if(raw&&raw->empty())visible=read({"/usr/bin/journalctl","--no-pager","-k","-b","-n","16","-o","json","--output-fields=MESSAGE,PRIORITY,__CURSOR"});
    return repairKernelEvidenceSafe(raw,visible);
}
std::optional<AudioUnitState> parseAudioUnitState(unsigned slot,std::string_view raw){
    if(slot>=units.size()||raw.empty()||raw.size()>4096||raw.back()!='\n')return {};
    AudioUnitState s;std::array<std::string*,11> fields{&s.id,&s.load,&s.active,&s.sub,&s.result,&s.enabled,&s.fragment,&s.dropins,&s.invocation,&s.job,&s.needReload};
    constexpr std::array<std::string_view,12> names{"Id","LoadState","ActiveState","SubState","Result","UnitFileState","FragmentPath","DropInPaths","InvocationID","Job","NeedDaemonReload","MainPID"};
    unsigned seen=0;while(!raw.empty()){auto n=raw.find('\n');auto row=raw.substr(0,n);raw.remove_prefix(n+1);auto p=row.find('=');if(p==row.npos)return {};auto name=row.substr(0,p),v=row.substr(p+1);auto i=std::find(names.begin(),names.end(),name);if(i==names.end()||v.size()>512||std::any_of(v.begin(),v.end(),[](unsigned char c){return c<32||c>126;}))return {};auto index=static_cast<unsigned>(i-names.begin());if(seen&(1u<<index))return {};seen|=1u<<index;if(index<fields.size())*fields[index]=v;else{auto r=std::from_chars(v.data(),v.data()+v.size(),s.pid);if(v.empty()||r.ec!=std::errc{}||r.ptr!=v.data()+v.size())return {};}}
    if(seen!=((1u<<names.size())-1)||s.id!=units[slot])return {};
    return s;
}
bool eligibleAudioRepair(unsigned slot,const AudioUnitState& s){return stock(slot,s)&&s.active=="failed"&&s.sub=="failed"&&s.pid==0&&invocation(s.invocation)&&(s.result=="exit-code"||s.result=="signal");}
bool verifiedAudioRepair(unsigned slot,const AudioUnitState& before,const AudioUnitState& a,const AudioUnitState& b){return eligibleAudioRepair(slot,before)&&running(slot,a)&&running(slot,b)&&a==b&&a.invocation!=before.invocation&&a.fragment==before.fragment&&a.enabled==before.enabled;}
ServiceDisposition repairServiceDisposition(unsigned slot,const AudioUnitState& s){
    if(slot>=units.size()||s.id!=units[slot])return ServiceDisposition::Unresolved;
    if(eligibleAudioRepair(slot,s))return ServiceDisposition::Eligible;
    if(!s.job.empty()&&s.job!="0")return ServiceDisposition::Unresolved;
    if(s.load=="not-found"&&s.active=="inactive"&&s.sub=="dead"&&s.pid==0&&s.fragment.empty()&&s.dropins.empty())return ServiceDisposition::NoEligibleFault;
    if(s.load=="loaded"&&s.active=="inactive"&&s.sub=="dead"&&s.pid==0&&s.result=="success"&&s.enabled=="disabled"&&s.needReload=="no")return ServiceDisposition::NoEligibleFault;
    if(running(slot,s))return ServiceDisposition::NoEligibleFault;
    return ServiceDisposition::Unresolved;
}
std::optional<AudioUnitState> readAudioRepairUnit(unsigned slot){auto unit=audioRepairUnit(slot);if(!unit)return {};const bool system=repairServiceSystem(slot);auto raw=captureDiagnosticInspection({"/usr/bin/systemctl",system?"--system":"--user","--no-pager","--no-ask-password","--all",std::string(properties),"show",unit},!system);return raw?parseAudioUnitState(slot,*raw):std::nullopt;}
std::optional<std::string> stockServiceRecoveryToken(unsigned slot,const AudioUnitState& state){
    if(!repairServiceSystem(slot)||!eligibleAudioRepair(slot,state))return {};
    std::string canonical="SP-SYSTEM-RECOVERY-V1\n"+std::to_string(slot)+"\n";
    std::apply([&](const auto&... fields){((canonical += [&](){using T=std::decay_t<decltype(fields)>;if constexpr(std::is_same_v<T,unsigned>)return std::to_string(fields);else return std::string(fields);}()+"\n"),...);},state.fields());
    std::array<unsigned char,SHA256_DIGEST_LENGTH> digest{};if(!SHA256(reinterpret_cast<const unsigned char*>(canonical.data()),canonical.size(),digest.data()))return {};
    constexpr char hex[]="0123456789abcdef";std::string token=std::to_string(slot)+":";for(auto v:digest){token+=hex[v>>4];token+=hex[v&15];}return token;
}
std::optional<unsigned> stockServiceRecoverySlot(std::string_view token){if(token.size()!=66||token[1]!=':'||!validPlanToken(token.substr(2)))return {};unsigned slot=token[0]>='4'&&token[0]<='9'?static_cast<unsigned>(token[0]-'0'):repairServiceCount;return repairServiceSystem(slot)?std::optional<unsigned>(slot):std::nullopt;}
Result recoverStockSystemService(std::string_view token){
    auto slot=stockServiceRecoverySlot(token);if(!slot||getuid()!=0||geteuid()!=0)return {125,false,"Stock service recovery refused."};
    if(!autonomousStorageSafe())return {125,false,"Root-side storage safety unavailable; no service start."};
    const auto unit=audioRepairUnit(*slot);
    auto raw=captureUpdateInspection({"/usr/bin/systemctl","--system","--no-pager","--no-ask-password","--all",std::string(properties),"show",unit},4);
    auto current=raw?parseAudioUnitState(*slot,*raw):std::nullopt;
    if(!current||stockServiceRecoveryToken(*slot,*current)!=std::optional<std::string>(std::string(token)))return {125,false,"Root-side service snapshot changed or is unavailable; no start."};
    if(!autonomousStorageSafe())return {125,false,"Root-side storage safety changed; no service start."};
    auto started=captureUpdateInspection({"/usr/bin/systemctl","--system","--no-pager","--no-ask-password","--job-mode=fail","start",unit},15);
    return started?Result{0,false,"Service start returned; independent verification required."}:Result{125,false,"Service start failed or uncertain. Manager job may persist; no retry."};
}
std::string audioRepairPlanReport(){std::ostringstream o;o<<"Autonomous audio-service recovery and selected system services (one reviewed attempt):\n";for(unsigned i=0;i<units.size();++i){auto s=readAudioRepairUnit(i);o<<units[i]<<": "<<(!s?"UNKNOWN":eligibleAudioRepair(i,*s)?"eligible failed service":repairServiceDisposition(i,*s)==ServiceDisposition::NoEligibleFault?"no eligible fault in sample":"UNRESOLVED - outside safe policy")<<(repairServiceSystem(i)?" [administrator required]":"")<<'\n';}o<<"Use --autonomous-repair for exact review and recovery. No service restart, rate-limit reset, enable, stop, or package changes.\n";return o.str();}
int executeAudioRepair(unsigned slot,const AudioUnitState& before,std::istream& in,std::ostream& out,const AudioRepairServices& s){try{
    if(!eligibleAudioRepair(slot,before)||!s.safe()){out<<"Unsafe or incomplete evidence; no service mutation.\n";return 1;}
    out<<"Confirmed failed enabled stock service: "<<audioRepairUnit(slot)<<" ("<<before.result<<"). "<<(repairServiceSystem(slot)?"Administrator authorization required. ":"")<<"Start once; dependencies may start. No automatic rollback to failed state. "<<(slot==6?"Network connections may change; do not use over a remote-only connection. ":slot==7?"Clock synchronization may adjust system time. ":"")<<"Type RECOVER: "<<std::flush;
    if(!approve(in)){out<<"Cancelled; no service mutation.\n";return 1;}
    auto current=s.read();if(!current||*current!=before||!s.safe()){out<<"Evidence changed or storage unsafe; no service mutation.\n";return 1;}
    if(!s.intent()){out<<"Durable intent unavailable; no service mutation.\n";return 1;}
    current=s.read();if(!current||*current!=before||!s.safe()){out<<"Evidence changed after intent; recovery pending; no start.\n";return 1;}
    if(!s.start()){out<<"Start failed or uncertain; manager job may persist. Recovery pending; no retry.\n";return 1;}
    auto a=s.read();s.wait();auto b=s.read();if(!a||!b||!verifiedAudioRepair(slot,before,*a,*b)||!s.safe()){out<<"Stable service recovery not verified; recovery pending. No retry or stop.\n";return 1;}
    if(!s.complete()){out<<"Service running but durable closure unverified; recovery pending.\n";return 1;}
    out<<"Service recovered: same new running invocation in two samples. Functional symptom testing still required.\n";return 0;
    }catch(...){out<<"Interrupted or unavailable; inspect recovery record before any retry.\n";return 1;}}
// Only non-empty, successful, untruncated simulations with exact no-removal token.
std::optional<PackageRecoveryPlan> packageRecoveryPlan(const Result& r){
    if(r.code!=0||r.truncated||r.output.empty()||r.output.size()>15000||r.output.back()!='\n')return {};
    auto token=aptPlanToken("repair",r.output);if(!token)return {};
    std::istringstream rows(r.output);std::string line;unsigned actions=0;std::set<std::string> seen;
    while(std::getline(rows,line)){
        if(std::any_of(line.begin(),line.end(),[](unsigned char c){return c<32||c>126;}))return {};
        if(line.rfind("E:",0)==0||line.rfind("W:",0)==0)return {};
        if(line.rfind("Inst ",0)==0||line.rfind("Conf ",0)==0){
            auto end=line.find(' ',5);if(end==std::string::npos||end==5||end+1>=line.size())return {};
            auto name=std::string_view(line).substr(5,end-5);if(name.front()=='-'||!std::all_of(name.begin(),name.end(),[](char c){return (c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='+'||c=='-'||c=='.'||c==':';}))return {};
            if(!seen.insert(line.substr(0,end)).second||++actions>64)return {}; // reviewed bounded transaction, no mass repair
        }
    }
    if(!actions)return {};
    return PackageRecoveryPlan{*token,r.output};
}
int executePackageRecovery(const PackageRecoveryPlan& reviewed,std::istream& in,std::ostream& out,const PackageRecoveryServices& s){try{
    auto parsed=packageRecoveryPlan({0,false,reviewed.preview});if(!parsed||parsed->token!=reviewed.token||!s.safe()){out<<"Invalid repair plan or unsafe storage; no package changes.\n";return 1;}
    out<<"Exact APT dependency repair simulation (no removals; package scripts and service changes may occur):\n"<<reviewed.preview<<"Plan SHA256: "<<reviewed.token<<"\nPackage repair is not automatically reversible; verified external backup recommended. Type REPAIR to authorize this plan once: "<<std::flush;
    for(char c:std::string_view("REPAIR\n"))if(in.get()!=c){out<<"Cancelled; no package changes.\n";return 1;}
    auto same=[&](){auto p=s.preview();return p&&p->token==reviewed.token&&p->preview==reviewed.preview;};
    if(!s.safe()||!same()){out<<"Evidence changed; review again. No package changes.\n";return 1;}
    if(!s.intent(reviewed)){out<<"Durable package intent unavailable; no package changes.\n";return 1;}
    if(!s.safe()||!same()||!s.safe()){out<<"Plan changed after intent; recovery pending. No package changes.\n";return 1;}
    if(!s.apply(reviewed.token)){out<<"APT repair failed or uncertain; recovery pending. Do not retry blindly.\n";return 1;}
    if(!s.safe()||!s.verify()||!s.safe()){out<<"Package audit or dependency verification failed; recovery pending. No automatic retry.\n";return 1;}
    if(!s.complete()){out<<"Package consistency observed but durable closure unverified; recovery pending.\n";return 1;}
    out<<"Package audit and dependency consistency verified; application symptoms still require retesting.\n";return 0;
    }catch(...){out<<"Interrupted or unavailable; inspect package recovery before retrying.\n";return 1;}}
int executeRepairSequence(std::istream& in,std::ostream& out,const std::function<int()>& packages,const std::function<int()>& services){try{
    const int p=packages();if(p!=0&&p!=3){out<<"Package stage unresolved or declined; service stage not attempted.\n";return 1;}
    out<<"Package stage closed or no fault verified. Type NEXT to collect fresh service evidence and review a single eligible start: "<<std::flush;
    for(char c:std::string_view("NEXT\n"))if(in.get()!=c){out<<"Sequence stopped; no service mutation.\n";return 1;}
    const int s=services();if(s==0||s==3){out<<"Bounded sequence ended. Recheck original symptoms; no automatic retries.\n";return 0;}
    out<<"Service stage unresolved or declined; stop and inspect.\n";return 1;
    }catch(...){out<<"Sequence interrupted; inspect recovery before proceeding.\n";return 1;}}
int executeRepairSweep(std::istream& in,std::ostream& out,const std::function<int()>& packages,const std::function<int(unsigned)>& service){try{
    const int p=packages();if(p!=0&&p!=3){out<<"Package stage unresolved; stop before service changes.\n";return 1;}
    out<<"Package stage closed or no fault verified. Type NEXT to inspect each supported service once; each eligible start needs its own RECOVER review: "<<std::flush;
    for(char c:std::string_view("NEXT\n"))if(in.get()!=c){out<<"Sequence stopped; no service mutation.\n";return 1;}
    // Network manager before DNS; audio server before session manager. One visit per slot.
    constexpr std::array<unsigned,repairServiceCount> order{8,6,4,7,5,0,1,2,3,9};
    unsigned repaired=0,skipped=0;
    for(auto slot:order){int s=service(slot);if(s==0)++repaired;else if(s==3)++skipped;else if(s==4){out<<"Unresolved evidence at "<<audioRepairUnit(slot)<<"; no subsequent action.\n";return 1;}else{out<<"Repair pass stopped at "<<audioRepairUnit(slot)<<"; no automatic retry or subsequent action.\n";return 1;}}
    out<<"Bounded pass ended: "<<repaired<<" verified starts, "<<skipped<<" without eligible fault, "<<0<<" unresolved/unknown. Recheck functional symptoms; no automatic retries.\n";return 0;
    }catch(...){out<<"Repair pass interrupted; inspect recovery before proceeding.\n";return 1;}}
bool verifyRepairSweepOutcome(std::ostream& out,const std::function<bool()>& safe,
 const std::function<bool()>& packages,const std::function<std::optional<AudioUnitState>(unsigned)>& read,
 const std::function<void()>& wait,const std::function<bool(unsigned)>& repaired){
 try {
    if(!safe()||!packages()){out<<"Final package or recovery safety evidence unavailable. No retry.\n";return false;}
    std::array<AudioUnitState,repairServiceCount> first;
    for(unsigned slot=0;slot<repairServiceCount;++slot){
      auto sample=read(slot);
      if(!sample||repairServiceDisposition(slot,*sample)!=ServiceDisposition::NoEligibleFault||(repaired(slot)&&!running(slot,*sample))){out<<"Final service evidence unresolved: "<<audioRepairUnit(slot)<<". No retry.\n";return false;}
      first[slot]=*sample;
    }
    wait();
    for(unsigned slot=0;slot<repairServiceCount;++slot){
      auto sample=read(slot);
      if(!sample||*sample!=first[slot]||repairServiceDisposition(slot,*sample)!=ServiceDisposition::NoEligibleFault){out<<"Final service evidence changed: "<<audioRepairUnit(slot)<<". No retry.\n";return false;}
    }
    if(!packages()||!safe()){out<<"Final package or recovery safety evidence changed. No retry.\n";return false;}
    out<<"Final package consistency and two stable service samples verified; functional symptoms still require retesting.\n";return true;
 }catch(...){out<<"Final verification interrupted; outcome unresolved. No retry.\n";return false;}
}
bool validDnsHost(std::string_view h){
 if(h.empty()||h.size()>128||h.find('.')==h.npos)return false;
 while(!h.empty()){const auto pos=h.find('.');auto label=h.substr(0,pos);if(label.empty()||label.size()>63||label.front()=='-'||label.back()=='-')return false;bool alpha=false;for(char c:label){if(c>='a'&&c<='z')alpha=true;else if(!(c>='0'&&c<='9')&&c!='-')return false;}if(pos==h.npos)return alpha;h.remove_prefix(pos+1);if(h.empty())return false;}return false;
}
std::optional<std::string> dnsRecoveryToken(std::string_view host,const AudioUnitState& state){if(!validDnsHost(host)||!running(4,state))return {};return state.invocation+":"+std::string(host);}
bool validDnsRecoveryToken(std::string_view token){return token.size()>33&&token[32]==':'&&invocation(token.substr(0,32))&&validDnsHost(token.substr(33));}
std::optional<AudioUnitState> readDnsResolver(){
 std::error_code ec;const auto path=std::filesystem::canonical("/etc/resolv.conf",ec);if(ec||path!="/run/systemd/resolve/stub-resolv.conf"||!adminTrustedExecutable("/usr/bin/resolvectl"))return {};
 auto raw=getuid()==0?captureUpdateInspection({"/usr/bin/systemctl","--system","--no-pager","--no-ask-password","--all",std::string(properties),"show",units[4]},4):captureDiagnosticInspection({"/usr/bin/systemctl","--system","--no-pager","--no-ask-password","--all",std::string(properties),"show",units[4]});auto s=raw?parseAudioUnitState(4,*raw):std::nullopt;return s&&running(4,*s)?s:std::nullopt;
}
Result recoverDnsCache(std::string_view token){
 if(!validDnsRecoveryToken(token)||getuid()!=0||geteuid()!=0||getgid()!=getegid()||!autonomousStorageSafe())return {125,false,"DNS cache trial refused: authority or storage evidence unavailable."};
 auto host=token.substr(33);auto before=readDnsResolver();if(!before||dnsRecoveryToken(host,*before)!=std::optional<std::string>(std::string(token))||probeDnsHost(host)!=DnsProbe::Failed||probeDnsHost(host)!=DnsProbe::Failed||!autonomousStorageSafe()||readDnsResolver()!=before)return {125,false,"Root-side resolver or lookup state changed; no cache flush."};
 auto result=captureUpdateInspection({"/usr/bin/resolvectl","flush-caches"},8);return result?Result{0,false,"DNS cache flush returned; independent verification required."}:Result{125,false,"DNS cache flush failed or uncertain; no retry."};
}
int executeDnsRecovery(std::string_view host,std::istream& in,std::ostream& out,const DnsRecoveryServices& s){try{
 if(!validDnsHost(host)||!s.safe()){out<<"Unsafe or incomplete evidence; no cache mutation.\n";return 1;}
 auto before=s.resolver();auto token=before?dnsRecoveryToken(host,*before):std::nullopt;if(!token){out<<"Supported stock stub resolver not established; no cache mutation.\n";return 1;}
 auto a=s.probe();s.wait();auto b=s.probe();if(a==DnsProbe::Resolved&&b==DnsProbe::Resolved){out<<"Two name lookups succeeded; no repair needed. Not proof of Internet connectivity.\n";return 3;}
 if(a!=DnsProbe::Failed||b!=DnsProbe::Failed){out<<"Lookup evidence unknown or inconsistent; no cache mutation.\n";return 1;}
 out<<"Two lookups failed for "<<host<<". Stale cache is one possible cause. Flush shared systemd-resolved DNS cache once; cached answers for other applications will be discarded. No DNS server, route or profile changes. Type FLUSH DNS: "<<std::flush;
 for(char c:std::string_view("FLUSH DNS\n"))if(in.get()!=c){out<<"Cancelled; no cache mutation.\n";return 1;}
 auto same=[&]{return s.safe()&&s.resolver()==before&&s.probe()==DnsProbe::Failed;};if(!same()){out<<"Evidence changed; no cache mutation.\n";return 1;}
 if(!s.intent(*token)){out<<"Durable intent unavailable; no cache mutation.\n";return 1;}if(!same()){out<<"Evidence changed after intent; recovery pending.\n";return 1;}
 if(!s.flush(*token)){out<<"Cache flush failed or uncertain; recovery pending, no retry.\n";return 1;}
 auto x=s.probe();s.wait();auto y=s.probe();if(x!=DnsProbe::Resolved||y!=DnsProbe::Resolved||s.resolver()!=before||!s.safe()){out<<"Name resolution not independently verified; recovery pending, no retry.\n";return 1;}
 if(!s.complete()){out<<"Resolution observed, durable closure uncertain; recovery pending.\n";return 1;}
 out<<"Two fresh lookups succeeded after flush. Requested name only, not Internet connectivity or root cause.\n";return 0;
}catch(...){out<<"Interrupted DNS recovery; inspect record before another attempt.\n";return 1;}}
std::string autonomousRepairPlanReport(){return audioRepairPlanReport()+"Sequence: --autonomous-repair-all runs packages then one bounded visit to each of ten supported services, with exact review for each eligible start; unknown evidence stays unresolved, failed or uncertain mutation stops the pass. A final read-only consistency gate rechecks packages and all supported service states twice.\nPackage recovery: --autonomous-repair-packages checks and simulates a bounded no-removal repair, requires exact review, durable intent and independent dpkg/dependency verification.\nGraphics symptom: --guided-auto-repair graphics-compositor offers a reviewed reversible XFCE compositor trial; no kernel driver changes.\nOffline ext image recovery: --storage-preflight then --storage-recover SOURCE DEST on independently verified healthy separate storage; original never repaired. DNS symptom: --repair-dns HOST offers a reviewed one-time cache flush only for a stock stub resolver and repeated failed name lookups. USB idle/input symptom: --usb-power-inventory and --repair-usb-power PORT support a reviewed reversible HID-only power-control trial. No resets or driver unbind. Bootloader, hardware drivers and physical faults require reviewed recovery environment; never guess or force repairs.\n";}
}
