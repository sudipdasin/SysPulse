// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/technology_operations.hpp"
#if defined(__linux__)
#include "syspulse/native/adaptive_ai.hpp"
#include "syspulse/native/native_upstream.hpp"
#endif
#include "syspulse/native/technology_evidence.hpp"
#include "syspulse/native/technology_live.hpp"
#include "syspulse/native/cleanerml_review.hpp"
#include "evidence_file.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <limits>
#include <sstream>
#if defined(__linux__)
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cerrno>
#endif
namespace syspulse::native {
namespace {
constexpr std::size_t limit=1024*1024;
std::optional<std::uint64_t> number(std::string_view s){
    int base=10;if(s.size()>2&&s.substr(0,2)=="0x"){s.remove_prefix(2);base=16;}
    std::uint64_t n{};auto r=std::from_chars(s.data(),s.data()+s.size(),n,base);
    if(s.empty()||r.ec!=std::errc{}||r.ptr!=s.data()+s.size()||n>static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))return {};
    return n;
}
std::vector<std::string_view> words(std::string_view s){
    std::vector<std::string_view> v;while(!s.empty()){
        auto a=s.find_first_not_of(" \t\r");if(a==s.npos)break;s.remove_prefix(a);
        auto b=s.find_first_of(" \t\r");v.push_back(s.substr(0,b));if(v.size()>4||b==s.npos)break;s.remove_prefix(b);
    }return v;
}
TechnologyOperationResult refuse(std::string s){return {2,std::move(s)+"\n"};}
#if defined(__linux__)
// No aliases, device paths, traversal or unpinned pathname inspection.
std::optional<std::string> admitted(const std::string& s,bool directory,bool privateOwned=false){
    auto fd=evidence_file::openPath(s,directory);struct stat st{};
    if(fd.n<0||fstat(fd.n,&st)||(directory?!S_ISDIR(st.st_mode):!evidence_file::regular(st)))return {};
    if(privateOwned&&(st.st_uid!=getuid()||(st.st_mode&0077)))return {};
    return s;
}
std::optional<std::string> readFile(const std::string& path){
    return evidence_file::readStable(path,limit);
}
#endif
}
std::optional<RescueMapEvidence> parseRescueMap(std::string_view data){
    if(data.empty()||data.size()>limit||data.back()!='\n'||data.find('\0')!=data.npos)return {};
    RescueMapEvidence result;bool header=false;
    while(!data.empty()){
        auto end=data.find('\n');auto line=data.substr(0,end);data.remove_prefix(end+1);
        if(!line.empty()&&line.back()=='\r')line.remove_suffix(1);
        if(std::any_of(line.begin(),line.end(),[](unsigned char c){return (c<32&&c!='\t')||c==127;}))return {};
        auto comment=line.find('#');line=line.substr(0,comment);auto w=words(line);if(w.empty())continue;
        if(!header){
            if((w.size()!=2&&w.size()!=3)||!number(w[0])||w[1].size()!=1||std::string_view("?*/-+FG").find(w[1][0])==line.npos)return {};
            if(w.size()==3){const auto pass=number(w[2]);if(!pass||!*pass||*pass>static_cast<std::uint64_t>(std::numeric_limits<int>::max())||w[2].find_first_not_of("0123456789")!=w[2].npos)return {};}
            header=true;continue;
        }
        if(w.size()!=3||w[2].size()!=1)return {};
        auto pos=number(w[0]),len=number(w[1]);if(!pos||!len||!*len||*pos!=result.represented||*len>static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())-result.represented)return {};
        std::uint64_t* target=nullptr;switch(w[2][0]){case '+':target=&result.rescued;break;case '?':target=&result.untried;break;case '*':target=&result.untrimmed;break;case '/':target=&result.unscraped;break;case '-':target=&result.bad;break;default:return {};}
        *target+=*len;result.represented+=*len;++result.extents;
    }
    if(!header||!result.extents)return {};
    return result;
}
TechnologyOperationResult technologyOperation(const std::vector<std::string>& args){
#if defined(__linux__)
    if(!getuid()||getuid()!=geteuid()||getgid()!=getegid())return refuse("Ordinary account required.");
    if(args.empty())return refuse("Operation required.");
    const auto& op=args[0];
    if(op=="filesystem-signature"&&args.size()==2)return filesystemSignature(args[1]);
    if(op=="journal-summary"&&args.size()==1)return journalSummary();
    if(op=="ai-review-archive"&&args.size()==2){auto r=adaptive::reviewArchive(args[1]);return r?TechnologyOperationResult{0,*r}:refuse("Qualification archive rejected; no state changed.");}
    if(op=="cleanerml-quarantine"||op=="cleanerml-restore"||op=="cleanerml-compact")return cleanerQuarantine(args);
    if(op=="restic-local"||op=="udisks-inventory"||op=="lynis-audit"||op=="recovery-local")return technologyLive(args);
    if(op=="duplicate-verify"||op=="image-fingerprint"||op=="verify-fingerprint")return technologyEvidence(args);
    if(op=="rescue-map"&&args.size()==2){auto bytes=readFile(args[1]);if(!bytes)return refuse("Mapfile must be a stable, bounded, regular local file.");auto m=parseRescueMap(*bytes);if(!m)return refuse("Invalid or unsupported mapfile; no coverage conclusion.");std::ostringstream out;out<<"GNU ddrescue mapfile evidence (represented bytes only)\nTotal: "<<m->represented<<"\nRescued: "<<m->rescued<<"\nUntried: "<<m->untried<<"\nUntrimmed: "<<m->untrimmed<<"\nUnscraped: "<<m->unscraped<<"\nBad: "<<m->bad<<"\nExtents: "<<m->extents<<"\nMapfile does not establish image integrity, expected source size or device identity.\n";return {0,out.str()};}
    if(op=="cleanerml-review"&&args.size()==2){if(!cleanerRuleReviewAvailable())return {3,"CleanerML review library unavailable in this build.\n"};auto bytes=evidence_file::readStable(args[1],65536);if(!bytes)return refuse("Rule must be a stable, bounded, regular local file.");auto rule=reviewCleanerRule(*bytes);if(!rule)return refuse("Rule rejected: unsupported or unsafe CleanerML subset; nothing executed.");return {0,cleanerRuleReviewReport(*rule)};}
    if((op=="cleanerml-preview"||op=="cleanerml-plan")&&args.size()==2){auto home=cleanerAccountHome();auto bytes=evidence_file::readStable(args[1],65536);if(!home||!bytes)return refuse("Account home or stable rule unavailable.");auto result=cleanerRulePreview(*bytes,*home,op=="cleanerml-plan");if(!result)return refuse("Rule or home rejected; no file changes.");return {0,*result};}
    // R145: unqualified third-party commands remain disabled until real binary and sandbox qualification.
    if(op=="partclone-info"&&args.size()==2){auto p=admitted(args[1],false,true);if(!p)return refuse("Select a regular local image, not a device or alias.");return {3,"Partclone execution not yet qualified; use native image fingerprint.\n"};}
    if(op=="partclone-check"&&args.size()==2){auto p=admitted(args[1],false,true);if(!p)return refuse("Select a regular local image, not a device or alias.");return {3,"Partclone execution not yet qualified; no image check executed.\n"};}
    if(op=="restic-snapshots"&&args.size()==3){auto p=admitted(args[1],true,true),key=admitted(args[2],false,true);if(!p||!key)return refuse("Select a private local repository and private password file, both owned by the current account.");return {3,"Restic execution not yet qualified; no repository opened.\n"};}
    if(op=="duplicate-preview"&&args.size()==2){auto p=admitted(args[1],true);if(!p)return refuse("Select a canonical local directory.");return {3,"Czkawka execution not yet qualified; use native duplicate verification.\n"};}
    if(op=="cleaner-inventory"&&args.size()==1)return {3,"BleachBit execution not yet qualified; no cleaner executed.\n"};
    if(op=="lynis-report"&&args.size()==2){auto bytes=readFile(args[1]);if(!bytes)return refuse("Report must be a stable, bounded, regular local file.");if(bytes->empty()||bytes->back()!='\n'||std::any_of(bytes->begin(),bytes->end(),[](unsigned char c){return (c<32&&c!='\n'&&c!='\t'&&c!='\r')||c==127;}))return refuse("Unrecognized or incomplete Lynis report.");std::istringstream in(*bytes);std::string l;unsigned warnings=0,suggestions=0,versions=0;while(std::getline(in,l)){if(!l.empty()&&l.back()=='\r')l.pop_back();if(l.find('\r')!=l.npos)return refuse("Embedded carriage return in Lynis report.");if(l.rfind("lynis_version=",0)==0){auto version=std::string_view(l).substr(14);if(version.empty()||version.size()>64||version.front()<'0'||version.front()>'9'||version.find_first_not_of("0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz.+-_")!=version.npos||++versions!=1)return refuse("Unrecognized or ambiguous Lynis version.");}auto finding=[&](std::string_view prefix,unsigned& count){if(l.rfind(prefix,0)!=0)return true;auto value=std::string_view(l).substr(prefix.size());if(value.find_first_not_of(" \t")==value.npos)return false;++count;return true;};if(!finding("warning[]=",warnings)||!finding("suggestion[]=",suggestions))return refuse("Empty Lynis finding rejected.");}if(versions!=1)return refuse("Unrecognized or incomplete Lynis report.");return {0,"Imported Lynis report counters (not independently authenticated):\nWarnings: "+std::to_string(warnings)+"\nSuggestions: "+std::to_string(suggestions)+"\nNo audit was executed; absence of findings does not establish security.\n"};}
    return refuse("Unknown operation or wrong argument count.");
#else
    (void)args;return refuse("Linux required.");
#endif
}
}
