// SPDX-License-Identifier: GPL-3.0-or-later
// Read-only adaptation of sysdiag kernel, process, memory and inode observations.
#include "syspulse/native/kernel_evidence.hpp"
#include "syspulse/native/maintenance_insights.hpp"
#include <charconv>
#include <fstream>
#include <sstream>
#include <set>
#include <sys/statvfs.h>
namespace syspulse::native {
namespace {
std::string_view trim(std::string_view s){auto first=s.find_first_not_of(" \t\r\n");if(first==s.npos)return {};return s.substr(first,s.find_last_not_of(" \t\r\n")-first+1);}
std::optional<std::uint64_t> number(std::string_view s,int base=10){s=trim(s);if(s.empty()||s.size()>20)return {};std::uint64_t n{};auto r=std::from_chars(s.data(),s.data()+s.size(),n,base);if(r.ec!=std::errc{}||r.ptr!=s.data()+s.size())return {};return n;}
std::string read(const char* path){std::ifstream f(path);char bytes[257];f.read(bytes,sizeof bytes);if(f.bad()||f.gcount()>=static_cast<std::streamsize>(sizeof bytes))return {};return std::string(bytes,static_cast<std::size_t>(f.gcount()));}
}
std::optional<std::string> selectedThp(std::string_view s){
    if(s.empty()||s.size()>128||s.find('\0')!=s.npos)return {};
    std::istringstream input{std::string(s)};std::set<std::string> seen;std::string token,selected;
    while(input>>token){const bool active=token.size()>2&&token.front()=='['&&token.back()==']';if(active)token=token.substr(1,token.size()-2);if(token!="always"&&token!="madvise"&&token!="never")return {};if(!seen.insert(token).second)return {};if(active){if(!selected.empty())return {};selected=token;}}
    if(selected.empty())return {};
    return selected;
}
std::optional<unsigned> parseMglruMask(std::string_view s){s=trim(s);auto value=s.substr(0,2)=="0x"?number(s.substr(2),16):number(s);if(!value||*value>65535)return {};return static_cast<unsigned>(*value);}
KernelEvidence collectKernelEvidence(){KernelEvidence k;k.taint=number(read("/proc/sys/kernel/tainted"));k.thp=selectedThp(read("/sys/kernel/mm/transparent_hugepage/enabled"));k.mglruMask=parseMglruMask(read("/sys/kernel/mm/lru_gen/enabled"));k.dirtyRatio=parseTuningNumber(read("/proc/sys/vm/dirty_ratio"),100);k.dirtyBackgroundRatio=parseTuningNumber(read("/proc/sys/vm/dirty_background_ratio"),100);struct statvfs st{};if(!statvfs("/",&st)&&st.f_files&&st.f_favail<=st.f_files)k.rootInodes=triage::Counters{st.f_files,st.f_favail};return k;}
std::string kernelEvidenceReport(const KernelEvidence& k,const Inspection& inventory){
    std::ostringstream out;out<<"Kernel and filesystem evidence (read-only)\n";
    out<<"Kernel taint: "<<(k.taint?std::to_string(*k.taint):"unknown")<<'\n';if(k.taint&&*k.taint)out<<"Review kernel logs; taint alone does not prove a fault.\n";
    out<<"Transparent huge pages: "<<k.thp.value_or("unknown")<<'\n';
    out<<"Multi-gen LRU: "<<(k.mglruMask?((*k.mglruMask&1)?"enabled":"disabled"):"unknown")<<'\n';
    auto percent=[](std::optional<unsigned> n){return n?std::to_string(*n)+"%":"unknown";};out<<"Dirty page ratios: "<<percent(k.dirtyRatio)<<" / background "<<percent(k.dirtyBackgroundRatio)<<'\n';
    if(triage::valid(k.rootInodes)){const auto free=triage::availablePercent(*k.rootInodes);out<<"Root inodes available: "<<k.rootInodes->available<<" / "<<k.rootInodes->total<<'\n';if(free<=2)out<<"PRIORITY REVIEW: root inode exhaustion risk.\n";else if(free<=10)out<<"REVIEW: low root inode availability.\n";}else out<<"Root inode capacity: unknown or not applicable.\n";
    if(inventory.processAvailable){unsigned blocked=0,zombie=0;for(const auto& p:inventory.processes){if(p.state=='D')++blocked;else if(p.state=='Z')++zombie;}out<<"Readable sample: "<<blocked<<" D-state, "<<zombie<<" zombie process rows.\n";out<<"Sample only; processes may exit or be unreadable.\n";if(blocked)out<<"Review persistent I/O stalls; do not kill automatically.\n";if(zombie)out<<"Review parent application; do not kill parent blindly.\n";}else out<<"Process-state evidence unavailable.\n";
    out<<"No kernel settings or process state changed.\n";return out.str();
}
}
