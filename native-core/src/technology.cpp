// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/technology.hpp"
#include <algorithm>
#include <sstream>
#if defined(__linux__)
#include "syspulse/native/admin_session.hpp"
#include "syspulse/native/archive_admission.hpp"
#include <unistd.h>
#endif
namespace syspulse::native {
const std::vector<Technology>& technologyCatalog(){
 static const std::vector<Technology> catalog={
 {"restic","restic","/usr/bin/restic","candidate","Encrypted repository-wide deduplication; backup adapter pending"},
 {"rclone","rclone","/usr/bin/rclone","managed separately","R140 managed upstream slot not inferred from distro binary"},
 {"timeshift","timeshift","/usr/bin/timeshift","existing","Reviewed OS snapshot adapter; restore qualification separate"},
 {"smartmontools","smartmontools","/usr/sbin/smartctl","existing","SMART health evidence"},
 {"udisks2","udisks2","/usr/bin/udisksctl","probe","Storage service status; no mount or repair"},
 {"sysstat","sysstat","/usr/bin/iostat","probe","Disk and CPU performance; historical sar optional"},
 {"atop","atop","/usr/bin/atop","candidate","Historical process activity"},
 {"lm-sensors","lm-sensors","/usr/bin/sensors","probe","Local sensor readings"},
 {"nvme-cli","nvme-cli","/usr/sbin/nvme","probe","Read-only NVMe inventory; privilege may limit coverage"},
 {"fwupd","fwupd","/usr/bin/fwupdmgr","probe","Local firmware inventory; no refresh or flash"},
 {"ddrescue","gddrescue","/usr/bin/ddrescue","candidate","Offline failing-media imaging; mutation adapter pending"},
 {"partclone","partclone","/usr/sbin/partclone.ext4","candidate","Offline filesystem imaging; mutation adapter pending"},
 {"bleachbit","bleachbit","/usr/bin/bleachbit","candidate","CleanerML rule admission required before cleanup"},
 {"czkawka","czkawka-cli","/usr/bin/czkawka_cli","candidate","Duplicate analysis; package may be unavailable"},
 {"lynis","lynis","/usr/bin/lynis","candidate","Security audit; bounded rule integration pending"},
 {"cockpit","cockpit","/usr/bin/cockpit-ws","reference","Administration design reference; no server installed"},
 {"packagekit","packagekit","/usr/bin/pkcon","candidate","Cross-distribution package operations"},
 {"stress-ng","stress-ng","/usr/bin/stress-ng","candidate","Controlled stress tests; not executed automatically"},
 {"memtest86+","memtest86+","/boot/memtest86+.bin","candidate","Boot-time memory testing; not probed as executable"},
 {"systemd","systemd","/usr/bin/systemctl","existing","Local service and journal inspection"},
 {"apt","apt","/usr/bin/apt-get","existing","Distribution-authenticated package management"},
 {"piuparts","piuparts","/usr/sbin/piuparts","developer-only","Isolated package lifecycle verification"},
 {"syft","syft","/usr/bin/syft","developer-only","SBOM candidate; not a desktop dependency"},
 {"grype","grype","/usr/bin/grype","developer-only","Vulnerability scanner candidate; not a desktop dependency"}
 };return catalog;
}
std::vector<TechnologyProbe> technologyProbes(std::string_view group){
 if(group=="performance")return {{"Memory and swap",{"/usr/bin/free","-m"}},{"Live CPU and paging (2 samples)",{"/usr/bin/vmstat","1","2"}},{"Disk I/O (2 samples)",{"/usr/bin/iostat","-x","-y","1","2"}},{"Today's recorded CPU history",{"/usr/bin/sar","-u"}},{"Hardware sensors",{"/usr/bin/sensors","-u"}}};
 if(group=="storage")return {{"Block devices",{"/usr/bin/lsblk","--json","--bytes","--output","NAME,TYPE,SIZE,FSTYPE,ROTA,DISC-GRAN"}},{"Mount topology",{"/usr/bin/findmnt","--json","--output","TARGET,FSTYPE"}},{"Root filesystem capacity",{"/usr/bin/df","-hP","/"}},{"UDisks device status",{"/usr/bin/udisksctl","status"}},{"NVMe inventory",{"/usr/sbin/nvme","list","-o","json"}}};
 if(group=="security")return {{"Package database audit",{"/usr/bin/dpkg","--audit"}},{"Failed system services",{"/usr/bin/systemctl","--system","--failed","--no-legend","--no-pager","--type=service"}},{"Systemd security exposure estimate",{"/usr/bin/systemd-analyze","security","--no-pager"}},{"Local firmware inventory",{"/usr/bin/fwupdmgr","get-devices","--json"}}};
 if(group=="cleanup")return {{"Root filesystem capacity",{"/usr/bin/df","-hP","/"}},{"Journal disk usage",{"/usr/bin/journalctl","--disk-usage","--no-pager"}},{"Obsolete package cache simulation",{"/usr/bin/apt-get","-s","-o","Debug::NoLocking=true","autoclean"}}};
 if(group=="packages")return {{"Optional desktop tools APT simulation",{"/usr/bin/apt-get","-s","--no-remove","-o","Debug::NoLocking=true","install","restic","sysstat","lm-sensors","udisks2","nvme-cli","fwupd","gddrescue","partclone","bleachbit","lynis"}}};
 return {};
}
bool technologyGroup(std::string_view group){return group=="inventory"||group=="performance"||group=="storage"||group=="security"||group=="cleanup"||group=="packages";}
static std::string display(std::string_view bytes){std::string s;constexpr std::size_t cap=12000;for(unsigned char c:bytes.substr(0,cap))s+=c=='\n'||c=='\t'||(c>=32&&c<127)?static_cast<char>(c):'?';if(bytes.size()>cap)s+="\nDisplay truncated; evidence incomplete.";return s;}
std::string technologyReport(std::string_view group,const TechnologyAvailable& available,const TechnologyCapture& capture){
 if(!technologyGroup(group))return "Unknown technology group; refused.\n";
 std::ostringstream out;out<<"SysPulse open-source technology centre: "<<group<<"\nLocal evidence only; device and service data may be private. No installation, cleanup, repair or firmware refresh requested. SysPulse requests no network access; OS services may operate independently.\n";
 if(group=="inventory"){
  for(const auto& t:technologyCatalog()){const bool probeable=std::string_view(t.executable).rfind("/usr/",0)==0;out<<t.id<<" | "<<t.stage<<" | "<<(probeable?(available(t.executable)?"trusted executable present":"absent or untrusted"):"not probed")<<"\n  "<<t.purpose<<"; package: "<<t.package<<"\n";}
  out<<"Presence does not prove compatibility. Candidate and developer-only tools are not operational integrations.\n";return out.str();
 }
 for(const auto& p:technologyProbes(group)){out<<"\n"<<p.name<<"\n";if(!available(p.arguments.front())){out<<"Unavailable: trusted utility missing.\n";continue;}const auto raw=capture(p.arguments);if(!raw){out<<"Unavailable: command failed, timed out, exceeded limits or access was restricted.\n";continue;}out<<(raw->empty()?"No visible output; not proof of health.":display(*raw))<<"\n";}
 out<<"\nReview evidence and coverage. No repair is implied. Package simulation is not installation authorization.\n";return out.str();
}
std::string technologyReport(std::string_view group){
#if defined(__linux__)
 if(!getuid()||getuid()!=geteuid()||getgid()!=getegid())return "Technology centre requires an ordinary account; refused.\n";
 return technologyReport(group,[](const std::string& path){return adminTrustedExecutable(path);},[](std::vector<std::string> args){return captureDiagnosticInspection(std::move(args));});
#else
 (void)group;return "Technology centre requires Linux.\n";
#endif
}
}
