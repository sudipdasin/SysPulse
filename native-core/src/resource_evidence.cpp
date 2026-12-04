// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/resource_evidence.hpp"
#include <charconv>
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>
#include <set>
#include <fstream>
#include <array>
#if defined(__linux__)
#include <fcntl.h>
#include <unistd.h>
#include <sys/vfs.h>
#include <linux/magic.h>
#include <filesystem>
#endif
namespace syspulse::native {
namespace {
using U=std::uint64_t;
std::string_view trim(std::string_view s){auto b=s.find_first_not_of(" \t\r\n");return b==s.npos?std::string_view{}:s.substr(b,s.find_last_not_of(" \t\r\n")-b+1);}
std::optional<U> number(std::string_view s){s=trim(s);U n{};if(s.empty()||s.size()>20)return {};auto r=std::from_chars(s.data(),s.data()+s.size(),n);if(r.ec!=std::errc{}||r.ptr!=s.data()+s.size())return {};return n;}
bool safe(std::string_view s,std::size_t max){return !s.empty()&&s.size()<=max&&s.find('\0')==s.npos;}
bool zramName(std::string_view s){return s.substr(0,4)=="zram"&&s.size()>4&&s.size()<=14&&s.substr(4).find_first_not_of("0123456789")==s.npos;}
#if defined(__linux__)
std::string readFile(const std::filesystem::path& path,std::size_t cap){std::ifstream f(path,std::ios::binary);if(!f)return {};std::string s(cap+1,'\0');f.read(s.data(),static_cast<std::streamsize>(s.size()));if(f.bad()||f.gcount()>static_cast<std::streamsize>(cap)||!f.eof())return {};s.resize(static_cast<std::size_t>(f.gcount()));return s;}
struct Fd{int n;~Fd(){if(n>=0)close(n);}Fd(const Fd&)=delete;Fd& operator=(const Fd&)=delete;explicit Fd(int x):n(x){}};
std::string readAt(int dir,const char* name){Fd file(openat(dir,name,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK));if(file.n<0)return {};std::array<char,4097> b{};std::size_t size=0;while(size<b.size()){auto n=read(file.n,b.data()+size,b.size()-size);if(n<0)return {};if(!n)return std::string(b.data(),size);size+=static_cast<std::size_t>(n);}return {};}
bool conventionalMount(std::string_view raw){if(!safe(raw,262144))return false;std::istringstream lines{std::string(raw)};std::string line;unsigned matches=0;while(std::getline(lines,line)){std::istringstream r(line);std::string id,parent,dev,root,mount,options,t;if(!(r>>id>>parent>>dev>>root>>mount>>options))return false;if(mount!="/sys/fs/cgroup")continue;if(++matches!=1||root!="/")return false;while(r>>t&&t!="-"){}if(t!="-"||!(r>>t)||t!="cgroup2")return false;}return matches==1;}
#endif
}
std::optional<ZramStats> parseZramStats(std::string_view s){if(!safe(s,1024))return {};std::istringstream r{std::string(s)};std::vector<U> v;std::string t;while(r>>t){auto n=number(t);if(!n||v.size()>=32)return {};v.push_back(*n);}if(v.size()<7||v[1]>v[2])return {};return ZramStats{v[0],v[1],v[2]};}
std::optional<SwapInventory> parseSwapInventory(std::string_view s){if(!safe(s,65536))return {};std::istringstream lines{std::string(s)};std::string line; if(!std::getline(lines,line))return {};{std::istringstream h(line);std::string a,b,c,d,e,x;if(!(h>>a>>b>>c>>d>>e)||(h>>x)||a!="Filename"||b!="Type"||c!="Size"||d!="Used"||e!="Priority")return {};}
    SwapInventory out;std::set<std::string> seen;while(std::getline(lines,line)){if(trim(line).empty())continue;std::istringstream r(line);std::string path,type,size,used,priority,extra;if(!(r>>path>>type>>size>>used>>priority)||(r>>extra)||path.empty()||path[0]!='/'||!seen.insert(path).second||seen.size()>256||(type!="file"&&type!="partition"))return {};auto cap=number(size),use=number(used);int p{};auto pr=std::from_chars(priority.data(),priority.data()+priority.size(),p);if(!cap||!*cap||!use||*use>*cap||pr.ec!=std::errc{}||pr.ptr!=priority.data()+priority.size())return {};if(path.substr(0,5)=="/dev/"&&zramName(std::string_view(path).substr(5))&&type=="partition")++out.zram;else ++out.other;}return out;}
std::optional<MemoryLimit> parseMemoryLimit(std::string_view s){if(trim(s)=="max")return MemoryLimit{true,0};auto n=number(s);if(!n)return {};return MemoryLimit{false,*n};}
HierarchyLimit summarizeHierarchy(const std::vector<std::optional<MemoryLimit>>& levels){
    HierarchyLimit out;out.complete=!levels.empty()&&levels.size()<=65;if(levels.size()>65)return out;
    for(const auto& v:levels){if(!v){out.complete=false;continue;}if(!v->unlimited&&(!out.tightest||v->bytes<*out.tightest))out.tightest=v->bytes;}return out;
}
std::optional<MemoryEvents> parseMemoryEvents(std::string_view s){if(!safe(s,4096))return {};std::istringstream lines{std::string(s)};std::string line;std::map<std::string,U> seen;while(std::getline(lines,line)){std::istringstream r(line);std::string k,v,x;if(!(r>>k>>v)||(r>>x)||k.size()>64||seen.size()>=32)return {};auto n=number(v);if(!n||!seen.emplace(k,*n).second)return {};}for(auto k:{"high","max","oom","oom_kill"})if(!seen.count(k))return {};return MemoryEvents{seen.at("high"),seen.at("max"),seen.at("oom"),seen.at("oom_kill")};}
std::optional<std::string> parseUnifiedCgroup(std::string_view s){if(!safe(s,65536))return {};std::istringstream lines{std::string(s)};std::string line;std::optional<std::string> found;while(std::getline(lines,line)){if(line.rfind("0::",0)!=0)continue;if(found)return {};std::string p=line.substr(3);if(p.empty()||p[0]!='/'||p.size()>4096||(p.size()>1&&p.back()=='/'))return {};for(unsigned char c:p)if(c<32||c==127)return {};std::size_t at=1;unsigned depth=0;while(at<p.size()){auto end=p.find('/',at);auto part=p.substr(at,end==p.npos?p.npos:end-at);if(part.empty()||part=="."||part==".."||part.size()>255||++depth>64)return {};if(end==p.npos)break;at=end+1;}found=p;}return found;}
ResourceEvidence collectResourceEvidence(){ResourceEvidence out;
#if defined(__linux__)
    out.swaps=parseSwapInventory(readFile("/proc/swaps",65536));std::error_code ec;std::filesystem::directory_iterator it("/sys/block",ec),end;unsigned scanned=0;ZramStats sum{};for(;!ec&&it!=end&&scanned<256;it.increment(ec),++scanned){auto name=it->path().filename().string();if(!zramName(name))continue;if(out.zramReadable>=32){out.zramPartial=true;break;}auto z=parseZramStats(readFile(it->path()/"mm_stat",1024));if(!z||z->original>UINT64_MAX-sum.original||z->compressed>UINT64_MAX-sum.compressed||z->allocated>UINT64_MAX-sum.allocated){out.zramPartial=true;continue;}sum.original+=z->original;sum.compressed+=z->compressed;sum.allocated+=z->allocated;++out.zramReadable;}if(ec||it!=end)out.zramPartial=true;if(out.zramReadable)out.zram=sum;
    auto path=parseUnifiedCgroup(readFile("/proc/self/cgroup",65536));if(!path||!conventionalMount(readFile("/proc/self/mountinfo",262144)))return out;Fd dir(open("/sys/fs/cgroup",O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW));struct statfs fs{};if(dir.n<0||fstatfs(dir.n,&fs)||fs.f_type!=CGROUP2_SUPER_MAGIC)return out;
    std::vector<std::optional<MemoryLimit>> maxLevels,highLevels;
    // A global root may not expose controller files; missing data stays unknown.
    auto addLevel=[&](){maxLevels.push_back(parseMemoryLimit(readAt(dir.n,"memory.max")));highLevels.push_back(parseMemoryLimit(readAt(dir.n,"memory.high")));};
    addLevel();
    std::size_t at=1;while(at<path->size()){auto stop=path->find('/',at);auto part=path->substr(at,stop==path->npos?path->npos:stop-at);int next=openat(dir.n,part.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);if(next<0)return out;close(dir.n);dir.n=next;addLevel();if(stop==path->npos)break;at=stop+1;}
    out.groupCurrent=number(readAt(dir.n,"memory.current"));out.groupMax=maxLevels.back();out.groupHigh=highLevels.back();out.visibleMax=summarizeHierarchy(maxLevels);out.visibleHigh=summarizeHierarchy(highLevels);out.groupEvents=parseMemoryEvents(readAt(dir.n,"memory.events"));
    if(parseUnifiedCgroup(readFile("/proc/self/cgroup",65536))!=path){out.groupCurrent.reset();out.groupMax.reset();out.groupHigh.reset();out.groupEvents.reset();out.visibleMax={};out.visibleHigh={};}
#endif
    return out;}
std::string resourceEvidenceReport(const PressureEvidence& p,const ResourceEvidence& r){std::ostringstream o;o.imbue(std::locale::classic());o<<"Resource contention and compression (read-only)\n";auto row=[&](const char* name,const std::optional<PressureLine>& v){o<<name<<": ";if(!v||!std::isfinite(v->avg10)||!std::isfinite(v->avg60)||!std::isfinite(v->avg300)||v->avg10<0||v->avg60<0||v->avg300<0||v->avg10>100||v->avg60>100||v->avg300>100){o<<"unknown\n";return;}o<<std::fixed<<std::setprecision(2)<<v->avg10<<" / "<<v->avg60<<" / "<<v->avg300<<"%\n";};o<<"Stall averages: 10 / 60 / 300 seconds.\n";row("CPU some",p.cpu?std::optional<PressureLine>(p.cpu->some):std::nullopt);row("Memory some",p.memory?std::optional<PressureLine>(p.memory->some):std::nullopt);row("Memory full",p.memory?p.memory->full:std::nullopt);row("I/O some",p.io?std::optional<PressureLine>(p.io->some):std::nullopt);row("I/O full",p.io?p.io->full:std::nullopt);o<<"Full: all non-idle tasks stalled; CPU full omitted at system scope.\n";
    if(r.swaps)o<<"Active swap entries: "<<r.swaps->zram<<" direct zram, "<<r.swaps->other<<" other.\n";else o<<"Active swap inventory: unknown.\n";
    if(r.zram){o<<"Zram readable devices: "<<r.zramReadable<<(r.zramPartial?" (partial)":"")<<'\n'<<"Zram original / compressed / allocated bytes: "<<r.zram->original<<" / "<<r.zram->compressed<<" / "<<r.zram->allocated<<'\n';if(r.zram->allocated)o<<"Original-to-allocated ratio: "<<std::fixed<<std::setprecision(2)<<static_cast<long double>(r.zram->original)/r.zram->allocated<<":1\n";}else o<<"Zram statistics: "<<(r.zramPartial?"incomplete":"no readable devices")<<".\n";
    auto limit=[&](const char* name,const std::optional<MemoryLimit>& v){o<<name<<": ";if(!v)o<<"unknown";else if(v->unlimited)o<<"max (local, ancestors may limit)";else o<<v->bytes<<" bytes";o<<'\n';};o<<"Current cgroup v2 (not whole-system capacity)\n"<<"Group memory current: ";if(r.groupCurrent)o<<*r.groupCurrent<<" bytes";else o<<"unknown";o<<'\n';limit("Group memory max",r.groupMax);limit("Group memory high",r.groupHigh);
    auto hierarchy=[&](const char* name,const HierarchyLimit& v){o<<name<<": ";if(v.tightest)o<<*v.tightest<<" bytes (known limit)";else if(v.complete)o<<"no finite visible limit";else o<<"unknown";if(!v.complete)o<<"; incomplete hierarchy";o<<'\n';};
    hierarchy("Visible hierarchy memory max",r.visibleMax);hierarchy("Visible hierarchy memory high",r.visibleHigh);o<<"Hidden ancestors and sibling usage may impose tighter constraints.\n";if(r.groupEvents){auto e=*r.groupEvents;o<<"Group events (cumulative): high "<<e.high<<", max "<<e.max<<", OOM "<<e.oom<<", OOM kills "<<e.kills<<'\n';if(e.oom||e.kills)o<<"REVIEW: group OOM history; not proof of a current shortage.\n";}else o<<"Group memory events: unknown.\n";o<<"No swap, cgroup or kernel settings changed.\n";return o.str();}
}
