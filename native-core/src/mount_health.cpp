// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/mount_health.hpp"
#include <fstream>
#include <sstream>
#include <unordered_set>
#include <vector>
#include <array>
#include <charconv>
namespace syspulse::native {
namespace {
bool number(std::string_view s,unsigned& n){if(s.empty())return false;auto p=std::from_chars(s.data(),s.data()+s.size(),n);return p.ec==std::errc{}&&p.ptr==s.data()+s.size();}
bool number(std::string_view s){unsigned n{};return number(s,n);}
constexpr std::string_view whitespace=" \t\r\v\f";
void split(std::string_view line,std::vector<std::string_view>& fields){fields.clear();while(!line.empty()){auto start=line.find_first_not_of(whitespace);if(start==line.npos)break;line.remove_prefix(start);auto end=line.find_first_of(whitespace);fields.push_back(line.substr(0,end));if(end==line.npos)break;line.remove_prefix(end);}}
bool opt(std::string_view s,std::string_view value){while(!s.empty()){auto p=s.find(',');if(s.substr(0,p)==value)return true;if(p==s.npos)break;s.remove_prefix(p+1);}return false;}
}
MountHealth parseMountHealth(std::string_view input){
    MountHealth out; if(input.empty()||input.size()>262144||input.find('\0')!=input.npos){out.partial=true;return out;}
    std::unordered_set<unsigned> ids;std::vector<std::string_view> f;f.reserve(16);
    if(input.back()!='\n')out.partial=true;
    while(!input.empty()){
        auto end=input.find('\n');auto line=input.substr(0,end);input=end==input.npos?std::string_view{}:input.substr(end+1);if(line.empty())continue;
        if(out.rows+out.invalid>=4096){out.partial=true;break;}
        if(line.size()>8192){++out.invalid;continue;}
        split(line,f);unsigned id=0;
        std::size_t sep=6;while(sep<f.size()&&f[sep]!="-")++sep;
        if(f.size()<10||sep+4!=f.size()||!number(f[0],id)||id==0||!number(f[1])||f[3].empty()||f[3][0]!='/'||f[4].empty()||f[4][0]!='/'){++out.invalid;continue;}
        const auto colon=f[2].find(':');const bool ro=opt(f[5],"ro"),rw=opt(f[5],"rw");if(colon==f[2].npos||!number(std::string_view(f[2]).substr(0,colon))||!number(std::string_view(f[2]).substr(colon+1))||ro==rw||!ids.insert(id).second){++out.invalid;continue;}
        ++out.rows;out.available=true;const auto& type=f[sep+1];const auto& source=f[sep+2];const bool readOnly=ro||opt(f[sep+3],"ro");
        if(f[4]=="/"){if(out.rootSeen){out.partial=true;out.rootReadOnly=out.rootReadOnly||readOnly;}else{out.rootSeen=true;out.rootReadOnly=readOnly;}}
        const bool ext=type=="ext2"||type=="ext3"||type=="ext4", ex=type=="exfat", nt=type=="ntfs"||type=="ntfs3";
        if(ext)++out.extFamily;
        if(ex)++out.exfat;
        if(nt)++out.ntfs;
        // Linux block major 7 identifies loop devices even if mount source is an alias.
        const bool loop=f[2].substr(0,colon)=="7"||(source.rfind("/dev/loop",0)==0&&number(std::string_view(source).substr(9)));
        if(loop){++out.loops;if(ext)++out.loopExt;if(readOnly)++out.loopReadOnly;}
        if(readOnly&&(ext||ex||nt||type=="btrfs"||type=="xfs"))++out.readOnlyData;
    }
    out.partial=out.partial||out.invalid||!out.rootSeen||!out.available;return out;
}
MountHealth collectMountHealth(){std::ifstream in("/proc/self/mountinfo",std::ios::binary);if(!in)return {};std::string data;std::array<char,4096> b{};while(in){in.read(b.data(),b.size());auto n=in.gcount();if(n>0)data.append(b.data(),static_cast<std::size_t>(n));if(data.size()>262144){MountHealth h;h.partial=true;return h;}}if(in.bad()){MountHealth h;h.partial=true;return h;}return parseMountHealth(data);}
std::string mountHealthReport(const MountHealth& h){std::ostringstream o;o<<"Mount safety: "<<(!h.available?"unavailable":h.partial?"partial":"mount namespace snapshot")<<'\n';if(!h.available)return o.str();o<<"Root mount: "<<(!h.rootSeen?"unknown":h.rootReadOnly?"READ ONLY - review storage errors":"read-write")<<'\n';o<<"Mount rows: "<<h.rows<<"; invalid: "<<h.invalid<<'\n'<<"Loop-backed mount rows: "<<h.loops<<"; ext-family: "<<h.extFamily<<"; exFAT: "<<h.exfat<<"; NTFS: "<<h.ntfs<<'\n'<<"Read-only data filesystem rows: "<<h.readOnlyData<<'\n';if(h.exfat)o<<"exFAT: do not assume Unix ownership or permissions are enforced per file.\n";if(h.loops)o<<"Loop-backed ext rows: "<<h.loopExt<<"; read-only loop rows: "<<h.loopReadOnly<<'\n'<<"Loop mounts: back up data and inspect backing storage before offline repair.\n";if(h.loopExt&&h.exfat)o<<"Loop ext and exFAT coexist; backing relationship unknown. Verify it before repair.\n";o<<"No mount changes or filesystem repairs performed.\n";return o.str();}
}
