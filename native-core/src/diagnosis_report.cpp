// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/diagnosis_report.hpp"
#include <algorithm>
#include <charconv>
#include <cstdint>
#include <iomanip>
#include <locale>
#include <optional>
#include <sstream>
#include <vector>
namespace syspulse::native {
namespace {
using V=std::string_view;
using N=std::uint64_t;
constexpr std::size_t evidenceLimit=64u*1024u;
V trim(V s){const auto a=s.find_first_not_of(" \t\r");return a==s.npos?V{}:s.substr(a,s.find_last_not_of(" \t\r")-a+1);}
std::vector<V> rows(V s){std::vector<V> r;while(!s.empty()){const auto p=s.find('\n');r.push_back(trim(s.substr(0,p)));if(p==s.npos)break;s.remove_prefix(p+1);}return r;}
std::optional<N> number(V s){N n{};s=trim(s);if(s.empty())return {};auto r=std::from_chars(s.data(),s.data()+s.size(),n);return r.ec==std::errc{}&&r.ptr==s.data()+s.size()?std::optional<N>{n}:std::nullopt;}
std::optional<N> value(const std::vector<V>& rs,V key){std::optional<N> v;for(auto r:rs)if(r.rfind(key,0)==0){auto n=number(r.substr(key.size()));if(!n||(v&&*v!=*n))return {};v=n;}return v;}
std::optional<N> extErrors(const std::vector<V>& rs){std::optional<N> v;for(auto r:rs){if(r.rfind("Filesystem: ext-family errors since check=",0)!=0&&r.rfind("CRITICAL: ext-family errors since check=",0)!=0)continue;constexpr V key="errors since check=";auto p=r.find(key);auto t=r.substr(p+key.size());auto n=number(t.substr(0,t.find(',')));if(n)v=std::max(v.value_or(0),*n);}return v;}
bool starts(const std::vector<V>& rs,V s){return std::any_of(rs.begin(),rs.end(),[&](V r){return r.rfind(s,0)==0;});}
// Fixed status vocabulary only: no arbitrary machine log text in the overview.
enum class Status {Clear,Unknown,Review,Hold};
std::optional<Status> state(V t){constexpr V words[]={"NO FLAG IN SAMPLE","UNKNOWN","REVIEW","HOLD"};for(unsigned i=0;i<4;++i){auto p=words[i];if(t.rfind(p,0)==0&&(t.size()==p.size()||V(" ;,.-").find(t[p.size()])!=V::npos))return static_cast<Status>(i);}return {};}
Status field(const std::vector<V>& rs,V prefix,V marker={}){std::optional<Status> result;for(auto r:rs){if(r.rfind(prefix,0)!=0)continue;r.remove_prefix(prefix.size());if(!marker.empty()){auto p=r.find(marker);if(p==r.npos)continue;r.remove_prefix(p+marker.size());}auto current=state(r);if(current)result=result?std::max(*result,*current):*current;}return result.value_or(Status::Unknown);}
const char* label(Status s){switch(s){case Status::Clear:return "NO FLAG IN SAMPLE";case Status::Review:return "REVIEW";case Status::Hold:return "HOLD";case Status::Unknown:return "UNKNOWN";}return "UNKNOWN";}
bool flagged(Status s){return s==Status::Review||s==Status::Hold;}
std::string fixed(double n,int digits=2){std::ostringstream o;o.imbue(std::locale::classic());o<<std::fixed<<std::setprecision(digits)<<n;return o.str();}
std::string gib(N n,double divisor){return fixed(static_cast<double>(n)/divisor)+" GiB";}
std::string pair(N n,N d){return gib(n,1048576.0)+" / "+gib(d,1048576.0)+" ("+fixed(100.0*static_cast<double>(n)/static_cast<double>(d),1)+"%)";}
std::string pressure(const std::vector<V>& rs,V key){std::optional<unsigned> hundredths;for(auto r:rs)if(r.rfind(key,0)==0){auto t=trim(r.substr(key.size()));if(t.empty()||t.back()!='%')return "unknown";t.remove_suffix(1);auto p=t.find('.');auto whole=number(t.substr(0,p));auto fraction=p==t.npos?std::optional<N>{0}:number(t.substr(p+1));if(!whole||!fraction||*whole>100||(p!=t.npos&&(t.size()-p-1!=2||*fraction>99)))return "unknown";auto n=static_cast<unsigned>(*whole*100+*fraction);if(n>10000||(hundredths&&*hundredths!=n))return "unknown";hundredths=n;}return hundredths?fixed(*hundredths/100.0)+"%":"unknown";}
}
std::string boundedDiagnosisReport(V report,bool receiptBounded){
    const std::size_t cap=receiptBounded?16000u:evidenceLimit;
    if(report.size()<=cap)return std::string(report);
    constexpr V footer="\nREPORT LIMIT REACHED: remaining sections omitted; evidence incomplete. No health or repair clearance inferred.\n";
    const auto end=report.rfind('\n',cap-footer.size()-1);
    return std::string(end==V::npos?V{}:report.substr(0,end+1))+std::string(footer);
}
std::string refinedDiagnosisOverview(V evidence){
    if(evidence.empty()||evidence.size()>evidenceLimit||evidence.find('\0')!=V::npos)return "DIAGNOSTIC OVERVIEW\nEvidence missing or outside the admitted report limit. No clearance.\n\n";
    const auto rs=rows(evidence);const auto errors=extErrors(rs);
    const bool hold=field(rs,"Storage safety: ")==Status::Hold||starts(rs,"HOLD: critical filesystem evidence")||starts(rs,"Persistent account storage recovery hold")||starts(rs,"Persistent account recovery hold")||errors.value_or(0)>0;
    const auto root=value(rs,"Root available bytes: "),rootTotal=value(rs,"Root total bytes: ");
    const auto ram=value(rs,"RAM total KiB: "),avail=value(rs,"RAM available KiB: "),swap=value(rs,"Swap total KiB: "),used=value(rs,"Swap used KiB: ");
    const auto system=field(rs,"System services: "),user=field(rs,"System services: ","; user services: "),pack=field(rs,"Packages: "),cool=field(rs,"Cooling: ");
    const auto rootState=field(rs,"Root capacity: "),inodes=field(rs,"Root capacity: "," space; "),rootRo=field(rs,"Root capacity: "," inodes; ");
    const auto io=field(rs,"Root capacity: ","Storage journal: I/O "),fs=field(rs,"Root capacity: ",", filesystem "),disk=field(rs,"Root capacity: ",", disk-health ");
    const auto mem=field(rs,"CPU/RAM: "),oom=field(rs,"CPU/RAM: ","OOM journal "),gpu=field(rs,"Graphics: "," DRM card rows; journal ");
    const auto xfce=field(rs,"XFCE extended status: ");
    const auto auth=field(rs,"Kernel: ","; authentication/security: "),kernel=field(rs,"Kernel: "),crashes=field(rs,"Kernel: ","; application crash: ");
    std::ostringstream o;o.imbue(std::locale::classic());
    o<<"DIAGNOSTIC OVERVIEW | evidence-based local report\n";
    o<<"Disposition: "<<(hold?"STORAGE MAINTENANCE HOLD - protect data first":"No storage hold established by this summary; independent checks still required")<<".\n";
    o<<"Read-only assessment. No repairs performed. Measurements are snapshots, not a health certificate.\n\n01  PRIORITY FINDINGS\n";
    if(hold){o<<"[P0] Storage integrity: HOLD. ";if(errors&&*errors)o<<"Highest ext-family error counter observed: "<<*errors<<" (not a count of unique events). ";o<<"Preserve readable data to separate healthy storage; verify backup and offline copy-first assessment before maintenance. Never run fsck on mounted media.\n";}
    if(flagged(system)||flagged(user))o<<"[P1] Failed services: system "<<label(system)<<"; user "<<label(user)<<". Identify failed units, dependencies and recent errors; verify function before closing. Do not restart blindly.\n";
    if(flagged(pack))o<<"[P1] Package consistency flagged. Review exact audit and no-removal simulation after storage clearance.\n";
    if(flagged(cool))o<<"[P1] Cooling flagged. Reduce load; inspect cooling before tuning.\n";
    if(flagged(rootState)||flagged(inodes)||flagged(rootRo))o<<"[P1] Root capacity or mount state flagged. Verify exact mount and space before any cleanup.\n";
    if(flagged(mem)||flagged(oom))o<<"[P1] Memory headroom or OOM evidence flagged. Inspect workload, repeat measurement and review swap.\n";
    if(flagged(gpu))o<<"[P1] Graphics journal flagged. Identify driver and reproduce symptom before changes.\n";
    if(flagged(auth)||flagged(kernel)||flagged(crashes))o<<"[P1] Kernel, authentication or crash evidence flagged. Inspect exact local records; no automatic security or kernel changes.\n";
    if(starts(rs,"Selected package local checksum verification: discrepancies"))o<<"[P1] Package file verification reported discrepancies or warnings. Exact affected files require local inspection; this is not proof of tampering.\n";
    if(flagged(xfce))o<<"[P1] XFCE configuration references require review. Check exact local component and reproduce the desktop symptom before changes.\n";
    if(starts(rs,"Held: "))o<<"[P2] Held packages detected. Review versions and security advisories; no automatic unhold.\n";
    if(std::any_of(rs.begin(),rs.end(),[](V r){return r.rfind("vm.",0)==0&&r.find("; conflicting candidates:")!=r.npos;}))o<<"[P2] Conflicting sysctl configuration candidates. Effective settings are measured separately; defer consolidation until storage is safe.\n";
    o<<"[P2] Resolve unknown or incomplete evidence in the detailed coverage below.\n\n02  RESOURCE SNAPSHOT\nRoot available: ";
    if(root&&(!rootTotal||*root<=*rootTotal)){o<<gib(*root,1073741824.0);if(rootTotal&&*rootTotal)o<<" of "<<gib(*rootTotal,1073741824.0)<<" ("<<fixed(100.0*static_cast<double>(*root)/static_cast<double>(*rootTotal),1)<<"%)";else o<<"; total not established";}else o<<"unknown";o<<".\n";
    o<<"RAM available: "<<(ram&&avail&&*ram&&*avail<=*ram?pair(*avail,*ram):"unknown")<<".\n";
    o<<"Swap used: "<<(swap&&used&&*swap&&*used<=*swap?pair(*used,*swap):swap&&used&&!*swap&&!*used?"none configured":"unknown")<<".\n";
    o<<"10-second average stall time: CPU "<<pressure(rs,"CPU stall avg10: ")<<"; memory "<<pressure(rs,"Memory stall avg10: ")<<"; I/O "<<pressure(rs,"I/O stall avg10: ")<<". PSI is not utilization.\n\n";
    o<<"03  COVERAGE AND CONFIDENCE\nRoot space: "<<label(rootState)<<"; inodes: "<<label(inodes)<<"; read-only root: "<<label(rootRo)<<".\n";
    o<<"Storage journal: I/O "<<label(io)<<"; filesystem "<<label(fs)<<"; disk health "<<label(disk)<<". Independent SMART and offline integrity remain separate.\n";
    o<<"Memory headroom: "<<label(mem)<<"; OOM journal: "<<label(oom)<<". Sustained workload not established.\n";
    o<<"Services: system "<<label(system)<<"; user "<<label(user)<<". Package audit: "<<label(pack)<<".\n";
    o<<"Cooling: "<<label(cool)<<". Graphics journal: "<<label(gpu)<<". Device enumeration is not a functional test.\n";
    o<<"Authentication journal: "<<label(auth)<<"; kernel: "<<label(kernel)<<"; application crashes: "<<label(crashes)<<". Not a security audit.\n";
    o<<"XFCE extended configuration: "<<label(xfce)<<". No live desktop function certification.\n";
    if(starts(rs,"Report capped;")||starts(rs,"REPORT LIMIT REACHED:"))o<<"Report completeness: original evidence truncated or limited; missing details are not negative findings.\n";
    o<<"Detailed native evidence follows. UNKNOWN means unverified, not healthy or faulty.\n\n";return o.str();
}
}
