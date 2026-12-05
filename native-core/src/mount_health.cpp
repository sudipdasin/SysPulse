// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/mount_health.hpp"
#include "mount_record.hpp"
#include <fstream>
#include <sstream>
#include <unordered_set>
#include <array>
namespace syspulse::native {
MountHealth parseMountHealth(std::string_view input){
    MountHealth out;
    if(input.empty()||input.size()>262144||input.find('\0')!=input.npos){out.partial=true;return out;}
    std::unordered_set<unsigned> ids;
    while(!input.empty()){
        if(out.rows+out.invalid>=4096){out.partial=true;break;}
        const auto end=input.find('\n');
        if(end==input.npos){out.partial=true;++out.invalid;break;} // never admit a torn row
        const auto line=input.substr(0,end);input.remove_prefix(end+1);
        auto r=mount_record::parse(line);
        if(!r||!ids.insert(r->id).second){++out.invalid;continue;}
        ++out.rows;out.available=true;
        if(r->target=="/"){if(out.rootSeen)out.partial=true;out.rootSeen=true;out.rootReadOnly=out.rootReadOnly||r->readOnly;}
        const auto type=r->fs;const auto source=r->source;
        const bool ext=type=="ext2"||type=="ext3"||type=="ext4",ex=type=="exfat",nt=type=="ntfs"||type=="ntfs3";
        if(ext)++out.extFamily;
        if(ex)++out.exfat;
        if(nt)++out.ntfs;
        unsigned loopNumber{};
        const bool loop=r->major==7||(source.rfind("/dev/loop",0)==0&&mount_record::number(source.substr(9),loopNumber));
        if(loop){++out.loops;if(ext)++out.loopExt;if(r->readOnly)++out.loopReadOnly;}
        if(r->readOnly&&(ext||ex||nt||type=="btrfs"||type=="xfs"))++out.readOnlyData;
    }
    out.partial=out.partial||out.invalid||!out.rootSeen||!out.available;return out;
}
MountHealth collectMountHealth(){std::ifstream in("/proc/self/mountinfo",std::ios::binary);if(!in)return {};std::string data;std::array<char,4096> b{};while(in){in.read(b.data(),b.size());auto n=in.gcount();if(n>0)data.append(b.data(),static_cast<std::size_t>(n));if(data.size()>262144){MountHealth h;h.partial=true;return h;}}if(in.bad()||!in.eof()){MountHealth h;h.partial=true;return h;}return parseMountHealth(data);}
std::string mountHealthReport(const MountHealth& h){std::ostringstream o;o<<"Mount safety: "<<(!h.available?"unavailable":h.partial?"partial":"mount namespace snapshot")<<'\n';if(!h.available)return o.str();o<<"Root mount: "<<(!h.rootSeen?"unknown":h.rootReadOnly?"READ ONLY - review storage errors":h.partial?"read-write row observed; coverage incomplete":"read-write")<<'\n';o<<"Mount rows: "<<h.rows<<"; invalid: "<<h.invalid<<'\n'<<"Loop-backed mount rows: "<<h.loops<<"; ext-family: "<<h.extFamily<<"; exFAT: "<<h.exfat<<"; NTFS: "<<h.ntfs<<'\n'<<"Read-only data filesystem rows: "<<h.readOnlyData<<'\n';if(h.exfat)o<<"exFAT: do not assume Unix ownership or permissions are enforced per file.\n";if(h.loops)o<<"Loop-backed ext rows: "<<h.loopExt<<"; read-only loop rows: "<<h.loopReadOnly<<'\n'<<"Loop mounts: back up data and inspect backing storage before offline repair.\n";if(h.loopExt&&h.exfat)o<<"Loop ext and exFAT coexist; backing relationship unknown. Verify it before repair.\n";o<<"No mount changes or filesystem repairs performed.\n";return o.str();}
}
