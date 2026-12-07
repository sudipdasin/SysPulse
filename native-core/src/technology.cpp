// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/technology.hpp"
#include "syspulse/native/apt_plan.hpp"
#if defined(__linux__)
#include "syspulse/native/technology_live.hpp"
#include "syspulse/native/native_upstream.hpp"
#include "syspulse/native/technology_qualification.hpp"
#include "syspulse/native/resource_evidence.hpp"
#endif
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
 {"restic","restic","/usr/bin/restic","local pilot","Bounded staged local repository workflow; upstream runtime qualification pending"},
 {"rclone","rclone","/usr/bin/rclone","managed separately","R140 managed upstream slot not inferred from distro binary"},
 {"timeshift","timeshift","/usr/bin/timeshift","existing","Reviewed OS snapshot adapter; restore qualification separate"},
 {"smartmontools","smartmontools","/usr/sbin/smartctl","existing","SMART health evidence"},
 {"udisks2","udisks2","/usr/bin/udisksctl","structured probe","Typed ObjectManager block and mount evidence; no mount or repair"},
 {"sysstat","sysstat","/usr/bin/iostat","probe","Disk and CPU performance; historical sar optional"},
 {"atop","atop","/usr/bin/atop","probe","Bounded system-only live sample; historical replay not qualified"},
 {"lm-sensors","lm-sensors","/usr/bin/sensors","probe","Local sensor readings"},
 {"nvme-cli","nvme-cli","/usr/sbin/nvme","probe","Read-only NVMe inventory; privilege may limit coverage"},
 {"fwupd","fwupd","/usr/bin/fwupdmgr","probe","Local firmware inventory; no refresh or flash"},
 {"ddrescue","gddrescue","/usr/bin/ddrescue","local pilot","Native map evidence and gated regular-file copy; upstream runtime pending"},
 {"partclone","partclone","/usr/sbin/partclone.ext4","local pilot","Gated regular-file clone/check/restore; upstream runtime pending"},
 {"bleachbit","bleachbit","/usr/bin/bleachbit","candidate","Native restricted cache quarantine and preview; upstream cleaner execution pending"},
 {"czkawka","czkawka-cli","/usr/bin/czkawka_cli","native alternative","Independent native duplicate hashing; upstream execution disabled"},
 {"lynis","lynis","/usr/sbin/lynis","local pilot","Restricted nonprivileged audit route; actual upstream execution pending"},
 {"cockpit","cockpit","/usr/bin/cockpit-ws","reference","Administration design reference; no server installed"},
 {"packagekit","packagekit","/usr/bin/pkcon","candidate","Cross-distribution package operations"},
 {"stress-ng","stress-ng","/usr/bin/stress-ng","candidate","Controlled stress tests; not executed automatically"},
 {"memtest86+","memtest86+","/boot/memtest86+.bin","candidate","Boot-time memory testing; not probed as executable"},
 {"systemd","systemd","/usr/bin/systemctl","existing","Local service and journal inspection"},
 {"apt","apt","/usr/bin/apt-get","existing","Distribution-authenticated package management"},
 {"piuparts","piuparts","/usr/sbin/piuparts","developer-only","Isolated package lifecycle verification"},
 {"syft","syft","/usr/bin/syft","developer-only","SBOM candidate; not a desktop dependency"},
 {"grype","grype","/usr/bin/grype","developer-only","Vulnerability scanner candidate; not a desktop dependency"},
 {"e2fsprogs","e2fsprogs","/usr/sbin/e2fsck","existing","Copy-first EXT checker route; real full checker qualification separate"},
 {"rsync","rsync","/usr/bin/rsync","existing","Offline tree archive and staged restore; isolated qualification"},
 {"procps","procps","/usr/bin/free","existing","Memory/paging evidence; native process monitoring"},
 {"util-linux","util-linux","/usr/bin/lsblk","existing","Block topology, mount evidence and reviewed storage operations"},
 {"iproute2","iproute2","/usr/bin/ip","existing","Local interfaces/routes and socket inspection"},
 {"dpkg","dpkg","/usr/bin/dpkg-query","existing","Installed package identity and audit"},
 {"gnupg","gpgv","/usr/bin/gpgv","existing","Signed update metadata verification; production acceptance separate"},
 {"network-manager","network-manager","/usr/bin/nmcli","existing","Wi-Fi state and reviewed radio control"},
 {"xfconf","xfconf","/usr/bin/xfconf-query","existing","Reviewed XFCE settings inspection and reversible changes"},
 {"xinput","xinput","/usr/bin/xinput","existing","Pointer diagnostics; bulk input disabling not supported"},
 {"ufw","ufw","/usr/sbin/ufw","existing","Reviewed firewall state inspection; no automatic rules"},
 {"openssl","openssl","/usr/bin/openssl","native library","OpenSSL crypto library linked; CLI presence independent of library readiness"},
 {"cleanerml","bleachbit","","native quarantine","Exact cache-file preview and reversible checksum-bound quarantine; no permanent deletion"},
 {"rescuezilla","rescuezilla","","reference","Separate bootable recovery environment; no embedded ISO"},
 {"pcp","pcp","/usr/bin/pmstat","candidate","Historical metric replay; no extra daemon enabled"},
 {"osquery","osquery","/usr/bin/osqueryi","candidate","Local system inventory; no general SQL execution enabled"},
 {"libnvme","libnvme1t64","","candidate","Native API not linked; existing NVMe CLI inventory separate"},
 {"mintupdate","mintupdate","/usr/bin/mintupdate","reference","Mint update policy reference; existing APT path independent"},
 {"mintreport","mintreport","/usr/bin/mintreport","reference","Mint troubleshooting reference; no upstream code imported"},
 {"libsystemd","libsystemd0","","native library","Bounded local current-boot journal severity summary; no message export"},
 {"apt-secure","apt","","existing","Distribution package authentication and separate signed SysPulse update gate"},
 {"tuf","python3-tuf","","reference","Threat-model reference; no TUF implementation or compliance claimed"},
 {"libguestfs","libguestfs-tools","/usr/bin/guestfish","developer-only","Offline VM inspection candidate; not installed by SysPulse"},
 {"libxml2","libxml2","","optional native library","Bounded CleanerML rule review when built with libxml2; no external entity loading"},
 {"libext2fs","e2fsprogs","","optional native library","EXT summary adapter; actual feature depends on build configuration"},
 {"libcurl","libcurl4t64","","native library","HTTPS transport for existing bounded cloud adapters; not a provider qualification"},
 {"json-c","libjson-c5","","native library","Native JSON parsing in Linux core"},
 {"zlib","zlib1g","","native library","Bounded archive and cloud support"},
 {"libblkid","libblkid1","","native library","Read-only filesystem signature identification of pinned regular images; no device writes"},
 {"libarchive","libarchive13t64","","native library","Bounded AI qualification ZIP evidence review; no extraction or activation"}
 };return catalog;
}
std::vector<TechnologyProbe> technologyProbes(std::string_view group){
 if(group=="performance")return {{"Memory and swap",{"/usr/bin/free","-m"}},{"Live CPU and paging (2 samples)",{"/usr/bin/vmstat","1","2"}},{"Disk I/O (2 samples)",{"/usr/bin/iostat","-x","-y","1","2"}},{"Today's recorded CPU history",{"/usr/bin/sar","-u"}},{"Today's recorded RAM history",{"/usr/bin/sar","-r"}},{"Today's recorded swap history",{"/usr/bin/sar","-S"}},{"Today's recorded queue history",{"/usr/bin/sar","-q"}},{"Atop system-level sample (2 samples)",{"/usr/bin/atop","-P","CPU,CPL,MEM,SWP,PAG,PSI","1","2"}},{"Hardware sensors",{"/usr/bin/sensors","-u"}}};
 if(group=="storage")return {{"Block devices",{"/usr/bin/lsblk","--json","--bytes","--output","NAME,TYPE,SIZE,FSTYPE,ROTA,DISC-GRAN"}},{"Mount topology",{"/usr/bin/findmnt","--json","--output","TARGET,FSTYPE"}},{"Root filesystem capacity",{"/usr/bin/df","-hP","/"}},{"UDisks device status",{"/usr/bin/udisksctl","status"}},{"NVMe inventory",{"/usr/sbin/nvme","list","-o","json"}},{"Failed mount units",{"/usr/bin/systemctl","--system","--failed","--type=mount","--no-pager","--no-legend"}},{"Current boot kernel warnings (last 80; permission may limit coverage)",{"/usr/bin/journalctl","--dmesg","--boot=0","--priority=warning","--lines=80","--no-pager","--output=short-monotonic"}},{"Persistent mount configuration verification (read-only)",{ "/usr/bin/findmnt","--verify","--verbose"}},{"Root filesystem inode capacity",{"/usr/bin/df","-iP","/"}}};
 if(group=="security")return {{"Package database audit",{"/usr/bin/dpkg","--audit"}},{"Failed system services",{"/usr/bin/systemctl","--system","--failed","--no-legend","--no-pager","--type=service"}},{"Systemd security exposure estimate",{"/usr/bin/systemd-analyze","security","--no-pager"}},{"Local firmware inventory",{"/usr/bin/fwupdmgr","get-devices","--json"}}};
 if(group=="cleanup")return {{"Root filesystem capacity",{"/usr/bin/df","-hP","/"}},{"Journal disk usage",{"/usr/bin/journalctl","--disk-usage","--no-pager"}},{"Obsolete package cache simulation",{"/usr/bin/apt-get","-s","-o","Debug::NoLocking=true","autoclean"}}};
 if(group=="packages")return {{"Optional tools cached package availability (no refresh)",{ "/usr/bin/apt-cache","policy","restic","sysstat","lm-sensors","udisks2","nvme-cli","fwupd","gddrescue","partclone","bleachbit","lynis","atop","e2fsprogs","rsync","czkawka-cli"}},{"Combined optional tool APT simulation (one missing package can prevent the plan)",{"/usr/bin/apt-get","-s","--no-remove","-o","Debug::NoLocking=true","install","restic","sysstat","lm-sensors","udisks2","nvme-cli","fwupd","gddrescue","partclone","bleachbit","lynis"}}};
 return {};
}
bool technologyGroup(std::string_view group){return group=="inventory"||group=="performance"||group=="storage"||group=="security"||group=="cleanup"||group=="packages";}
static std::string display(std::string_view bytes){std::string s;constexpr std::size_t cap=12000;for(unsigned char c:bytes.substr(0,cap))s+=c=='\n'||c=='\t'||(c>=32&&c<127)?static_cast<char>(c):'?';if(bytes.size()>cap)s+="\nDisplay truncated; evidence incomplete.";return s;}
std::string technologyReport(std::string_view group,const TechnologyAvailable& available,const TechnologyCapture& capture){
 if(!technologyGroup(group))return "Unknown technology group; refused.\n";
 std::ostringstream out;out<<"SysPulse open-source technology centre: "<<group<<"\nLocal evidence only; device and service data may be private. No installation, cleanup, repair or firmware refresh requested. SysPulse requests no network access; OS services may operate independently.\n";
 if(group=="inventory"){
  for(const auto& t:technologyCatalog()){const bool probeable=std::string_view(t.executable).rfind("/usr/",0)==0;out<<t.id<<" | "<<t.stage<<" | "<<(probeable?(available(t.executable)?"trusted executable present":"absent or untrusted"):"not probed")<<"\n  "<<t.purpose<<"; package: "<<t.package<<"\n";}
#if defined(__linux__)
  out<<"\nDisposable qualification prerequisites (presence only; no fixture executed)\n";
  for(const auto id:{"restic","ddrescue","partclone","rsync","rclone","e2fsprogs"}){
   const auto required=technologyQualificationPrerequisites(id);unsigned missing=0;
   out<<id<<": ";for(const auto& path:required)if(!available(path)){++missing;out<<"missing/untrusted "<<path<<"; ";}
   out<<(missing?"blocked":"eligible to run disposable fixture; not yet qualified")<<"\n";
  }
#endif
  out<<"Presence does not prove compatibility. Candidate and developer-only tools are not operational integrations. Native evidence and native alternatives are not upstream execution.\n";return out.str();
 }
 unsigned observed=0,missing=0,unavailable=0,empty=0,truncated=0;
 for(const auto& p:technologyProbes(group)){
  out<<"\n"<<p.name<<"\n";
  if(!available(p.arguments.front())){++missing;out<<"Unavailable: trusted utility missing.\n";continue;}
  const auto raw=capture(p.arguments);
  if(!raw){++unavailable;out<<"Unavailable: command failed, timed out, exceeded limits or access was restricted.\n";continue;}
  if(raw->find_first_not_of(" \t\r\n")==raw->npos){++empty;out<<"No visible output; not proof of health.\n";continue;}
  // External output is quoted line by line; it cannot introduce report sections or coverage markers.
  const bool clipped=raw->size()>12000;
  if(clipped)++truncated;else ++observed;
  out<<(clipped?"Evidence status: TRUNCATED\n":"Evidence status: OBSERVED_OUTPUT_ONLY\n");
  const auto safe=display(raw->substr(0,12000));std::istringstream lines(safe);std::string line;
  while(std::getline(lines,line))out<<"  | "<<line<<'\n';
  if(clipped)out<<"Display truncated; evidence incomplete.\n";
 }
 out<<"\nProbe coverage: "<<observed<<" observed, "<<missing<<" missing/untrusted, "<<unavailable<<" unavailable, "<<empty<<" no visible output, "<<truncated<<" truncated.\n";

 if(group=="packages")out<<"\nIndividual offline plans: syspulse-inspect --technology-package TOOL_ID (fixed allowlist). Cached availability is not a fresh repository check.\n";
 out<<"\nReview evidence and coverage. No repair is implied. Package simulation is not installation authorization.\n";return out.str();
}
const std::vector<std::string_view>& optionalTechnologyIds(){
 static const std::vector<std::string_view> ids={"restic","sysstat","lm-sensors","udisks2","nvme-cli","fwupd","ddrescue","partclone","bleachbit","lynis","atop","e2fsprogs","rsync","czkawka","rclone","timeshift","smartmontools"};
 return ids;
}
std::vector<TechnologyProbe> technologyPackageProbes(std::string_view id){
 const auto& ids=optionalTechnologyIds();
 if(std::find(ids.begin(),ids.end(),id)==ids.end())return {};
 for(const auto& t:technologyCatalog())if(id==t.id)return {
  {"Cached package availability",{"/usr/bin/apt-cache","policy",t.package}},
  {"Individual no-remove simulation",{"/usr/bin/apt-get","-s","--no-remove","--no-install-recommends","install",t.package}}};
 return {};
}
// A cache hit must identify the requested package and a usable candidate. No
// assumption that a successful exit or arbitrary nonempty output proves availability.
static bool packageCacheIdentity(std::string_view package,std::string_view raw){
 if(raw.empty()||raw.size()>12000||raw.back()!='\n'||std::any_of(raw.begin(),raw.end(),[](unsigned char c){return (c<32&&c!='\n'&&c!='\t')||c==127;}))return false;
 std::istringstream input{std::string(raw)};std::string header,installed,candidate,table;
 if(!std::getline(input,header)||!std::getline(input,installed)||!std::getline(input,candidate)||!std::getline(input,table)||header!=std::string(package)+":"||table!="  Version table:")return false;
 const auto version=[](std::string_view value,bool allowNone){
  if(value=="(none)")return allowNone;
  return !value.empty()&&value.size()<=256&&value.front()>='0'&&value.front()<='9'&&value.find_first_not_of("0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz.+~:-")==value.npos;
 };
 if(installed.rfind("  Installed: ",0)||candidate.rfind("  Candidate: ",0)||!version(std::string_view(installed).substr(13),true)||!version(std::string_view(candidate).substr(13),false))return false;
 const auto selected=std::string_view(candidate).substr(13);unsigned found=0;std::string line;
 while(std::getline(input,line)){
  if(line.empty())continue;
  if(line.front()!=' '||line.find_first_not_of(" \t")==line.npos)return false;
  auto row=std::string_view(line);row.remove_prefix(row.find_first_not_of(" \t"));
  if(row.rfind("*** ",0)==0)row.remove_prefix(4);
  const auto space=row.find_first_of(" \t");
  if(space!=row.npos&&row.substr(0,space)==selected){auto priority=row.substr(space);const auto first=priority.find_first_not_of(" \t");if(first!=priority.npos){priority.remove_prefix(first);if(!priority.empty()&&priority.front()=='-')priority.remove_prefix(1);if(!priority.empty()&&priority.find_first_not_of("0123456789")==priority.npos)++found;}}
 }
 return found==1;
}
// APT can print advisory or warning lines while returning exit zero.
static bool cleanSimulation(std::string_view raw){
 if(raw.empty()||raw.back()!='\n'||std::any_of(raw.begin(),raw.end(),[](unsigned char c){return (c<32&&c!='\n'&&c!='\t')||c==127;}))return false;
 std::istringstream input{std::string(raw)};std::string line;while(std::getline(input,line)){auto at=line.find_first_not_of(" \t");if(at==line.npos)continue;auto row=std::string_view(line).substr(at);if(row.rfind("W:",0)==0||row.rfind("E:",0)==0||row.rfind("N:",0)==0||row.rfind("Remv ",0)==0||row.rfind("Purg ",0)==0)return false;}return aptPlanToken("install",raw).has_value();
}
TechnologyPackageResult technologyPackagePlan(std::string_view id,const TechnologyAvailable& available,const TechnologyCapture& capture){
 const auto probes=technologyPackageProbes(id);
 if(probes.empty())return {2,"Unknown or non-optional tool ID; refused.\n"};
 std::ostringstream out;out<<"Individual package preview: "<<id<<"\nLocal cached APT metadata only. No installation, refresh or removal authorized.\n";
 bool complete=true;
 for(const auto& p:probes){out<<"\n"<<p.name<<"\n";
  if(!available(p.arguments.front())){complete=false;out<<"Unavailable: trusted utility missing.\n";continue;}
  const auto raw=capture(p.arguments);
  if(!raw||raw->empty()||raw->size()>12000){complete=false;out<<"Incomplete: command failed, no visible output, timeout or report limit.\n";if(raw&&!raw->empty())out<<display(*raw)<<"\n";continue;}
  if(p.arguments.front()=="/usr/bin/apt-cache"&&!packageCacheIdentity(p.arguments.back(),*raw)){complete=false;out<<"Incomplete: cached package identity or candidate not established.\n";}
  if(p.arguments.front()=="/usr/bin/apt-get"&&!cleanSimulation(*raw)){complete=false;out<<"Incomplete: simulation totals or actions could not be validated.\n";}
  out<<display(*raw)<<"\n";
 }
 out<<"\n"<<(complete?"Simulation completed; review the proposed changes.":"Preview incomplete; no package readiness established.")<<" No installation authorization.\n";
 return {complete?0:3,out.str()};
}
TechnologyPackageResult technologyPackagePlan(std::string_view id){
#if defined(__linux__)
 if(!getuid()||getuid()!=geteuid()||getgid()!=getegid())return {4,"Technology package preview requires an ordinary account; refused.\n"};
 return technologyPackagePlan(id,[](const std::string& path){return adminTrustedExecutable(path);},[](std::vector<std::string> args){return captureDiagnosticInspection(std::move(args));});
#else
 (void)id;return {4,"Linux required.\n"};
#endif
}
std::string technologyReport(std::string_view group){
#if defined(__linux__)
 if(!getuid()||getuid()!=geteuid()||getgid()!=getegid())return "Technology centre requires an ordinary account; refused.\n";
 auto result=technologyReport(group,[](const std::string& path){return adminTrustedExecutable(path);},[](std::vector<std::string> args){return captureDiagnosticInspection(std::move(args));});if(group=="performance")result+="\n"+resourceEvidenceReport(collectPressure(),collectResourceEvidence());if(group=="storage"){auto typed=technologyLive({"udisks-inventory"});result+="\n"+typed.report;}if(group=="security")result+="\n"+journalSummary().report;if(group=="inventory"){result+="\nPrivate historical qualification receipts (not authorization)\n";for(const auto id:{"restic","ddrescue","partclone","rsync","rclone","e2fsprogs"})result+=std::string(id)+": "+technologyQualificationHistory(id)+"\n";}return result;
#else
 (void)group;return "Technology centre requires Linux.\n";
#endif
}
}
