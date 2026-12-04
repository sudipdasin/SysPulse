// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/smart_live.hpp"
#include "syspulse/native/smart_evidence.hpp"
#include "syspulse/native/admin_session.hpp"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <optional>
#include <tuple>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>
namespace syspulse::native {
std::string captureSmartDisk(const std::string&);
namespace {
bool digits(std::string_view s){return !s.empty()&&s.size()<=6&&s.front()!='0'&&std::all_of(s.begin(),s.end(),[](char c){return c>='0'&&c<='9';});}
using Identity=std::tuple<dev_t,ino_t,dev_t,std::string>;
std::optional<Identity> identity(const std::string& name){
    if(!smartDiskName(name))return {};
    struct stat s{};if(lstat(("/dev/"+name).c_str(),&s)||!S_ISBLK(s.st_mode))return {};
    std::ifstream f("/sys/block/"+name+"/dev");std::string id;if(!std::getline(f,id)||id!=std::to_string(major(s.st_rdev))+":"+std::to_string(minor(s.st_rdev)))return {};
    std::ifstream seq("/sys/block/"+name+"/diskseq");std::string generation;if(!std::getline(seq,generation)||generation.empty()||generation.size()>20||!std::all_of(generation.begin(),generation.end(),[](char c){return c>='0'&&c<='9';}))return {};
    return Identity{s.st_dev,s.st_ino,s.st_rdev,generation};
}
}
bool smartDiskName(std::string_view n){
    if(n.size()>=3&&n.size()<=6&&n.substr(0,2)=="sd")return std::all_of(n.begin()+2,n.end(),[](char c){return c>='a'&&c<='z';});
    if(n.substr(0,4)!="nvme"||n.size()>19)return false;
    auto p=n.find('n',4);return p!=n.npos&&(n.substr(4,p-4)=="0"||digits(n.substr(4,p-4)))&&digits(n.substr(p+1));
}
std::vector<std::string> smartReadArguments(std::string_view n){
    if(!smartDiskName(n))return {};
    std::vector<std::string> out{"/usr/sbin/smartctl","-j","-H","-A"};
    if(n.substr(0,2)=="sd")out.insert(out.end(),{"-d","sat","-n","standby,3,5"});else out.insert(out.end(),{"-d","nvme"});
    out.push_back("/dev/"+std::string(n));return out;
}
std::string smartLiveAssessment(std::string_view json,unsigned code,bool capped){
    // Standby (3), unsupported power-mode (5), and failed open are unknown, not healthy.
    // No raw JSON identifiers are passed through the existing evidence parser.
    if(code==3||code==5)return "Unknown or partial SMART evidence (standby, unsupported power check or acquisition failure).";
    const auto safe=smartEvidenceJson(json,code,capped);
    if(safe.find("\"health\":\"critical\"")!=safe.npos)return "Critical SMART evidence (back up data; investigate). "+safe;
    if(safe.find("\"health\":\"warning\"")!=safe.npos)return "SMART warning (review and monitor). "+safe;
    if(safe.find("\"health\":\"passed\"")!=safe.npos)return "SMART snapshot passed; not a reliability guarantee. "+safe;
    return "Unknown or partial SMART evidence (access, standby or unsupported device possible). "+safe;
}
std::string smartLiveReport(const std::string& disk){
    std::string report="SMART evidence (read-only, explicit request)\nNo self-tests, configuration changes or administrator escalation.\nOpening a device may wake it; SATA standby check is best effort.\n";
    if(!disk.empty()&&!smartDiskName(disk))return report+"Invalid whole-disk name.\n";
    if(!getuid()||getuid()!=geteuid())return report+"Unavailable: use an ordinary account.\n";
    if(!adminTrustedExecutable("/usr/sbin/smartctl"))return report+"Unavailable: trusted smartctl not installed or executable.\nOptional dependency: smartmontools.\n";
    std::vector<std::string> names;bool partial=false;
    if(!disk.empty())names.push_back(disk);else{
        std::error_code ec;std::filesystem::directory_iterator it("/sys/block",ec),end;unsigned scanned=0;
        while(!ec&&it!=end){if(++scanned>256){partial=true;break;}auto name=it->path().filename().string();if(smartDiskName(name))names.push_back(name);it.increment(ec);}
        partial=partial||bool(ec);std::sort(names.begin(),names.end());if(names.size()>4){partial=true;names.resize(4);}
    }
    if(names.empty())return report+"No eligible SATA/SAT or NVMe whole disks found; inventory may be unavailable.\n";
    if(partial)report+="Inventory partial; at most four disks per GUI request.\n";
    for(const auto& name:names){auto before=identity(name);report+="Disk "+name+": ";if(!before){report+="Unavailable: direct block device identity not verified.\n";continue;}auto result=captureSmartDisk(name);auto after=identity(name);report+=after&&before==after?result:"Unknown: device identity changed or disappeared during probe.";report+='\n';}
    return report;
}
}
