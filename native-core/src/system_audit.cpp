// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/system_audit.hpp"
#include "syspulse/native/archive_admission.hpp"
#include "syspulse/native/maintenance_insights.hpp"
#include <algorithm>
#include <filesystem>
#include <sstream>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cerrno>
namespace syspulse::native {
namespace {
namespace fs=std::filesystem;
constexpr std::array<const char*,8> keys{{"vm.swappiness","vm.vfs_cache_pressure","vm.page-cluster","vm.dirty_ratio","vm.dirty_background_ratio","vm.dirty_bytes","vm.dirty_background_bytes","kernel.sched_autogroup_enabled"}};
constexpr std::array<unsigned,8> maxima{{200,100000,31,100,100,4294967295U,4294967295U,1}};
constexpr std::array<const char*,16> packages{{"libinput10","libinput-bin","xserver-xorg-input-libinput","xfce4-settings","xfwm4","thunar","libgtk-3-0t64","picom","brave-browser","tlp","preload","zram-tools","wine","winehq-staging","lutris","flatpak"}};
std::string_view trim(std::string_view s){auto a=s.find_first_not_of(" \t\r\n");return a==s.npos?std::string_view{}:s.substr(a,s.find_last_not_of(" \t\r\n")-a+1);}
std::string_view next(std::string_view& s){auto p=s.find('\n');auto r=s.substr(0,p);s=p==s.npos?std::string_view{}:s.substr(p+1);return r;}
bool token(std::string_view s){return !s.empty()&&s.size()<=120&&std::all_of(s.begin(),s.end(),[](unsigned char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||std::string_view(".+:~_-").find(c)!=std::string_view::npos;});}
struct Fd{int n;~Fd(){if(n>=0)close(n);}};
std::optional<std::string> bounded(const fs::path& path,std::size_t max){Fd f{open(path.c_str(),O_RDONLY|O_NONBLOCK|O_NOFOLLOW|O_CLOEXEC)};struct stat st{};if(f.n<0||fstat(f.n,&st)||!S_ISREG(st.st_mode)||st.st_size<0)return {};std::string s;std::array<char,4096> b{};while(s.size()<=max){auto n=read(f.n,b.data(),std::min(b.size(),max+1-s.size()));if(n<0&&errno==EINTR)continue;if(n<0)return {};if(!n)return s.size()<=max&&s.find('\0')==s.npos?std::optional<std::string>(std::move(s)):std::nullopt;s.append(b.data(),static_cast<std::size_t>(n));}return {};}
std::string state(const fs::path& p){struct stat st{};if(lstat(p.c_str(),&st)==0)return S_ISREG(st.st_mode)?"present":"present (not regular)";return errno==ENOENT?"absent":"unknown";}
void collectDir(TuningCandidates& c,const fs::path& p,unsigned& scanned){std::error_code ec;fs::directory_iterator i(p,ec),end;if(ec){if(ec!=std::errc::no_such_file_or_directory)c.partial=true;return;}for(;!ec&&i!=end;i.increment(ec)){if(++scanned>256){c.partial=true;break;}if(i->path().extension()!=".conf")continue;auto data=bounded(i->path(),32768);if(data)inspectTuningConfig(c,*data);else c.partial=true;}if(ec)c.partial=true;}
std::string unitSummary(bool user){auto args=std::vector<std::string>{"/usr/bin/systemctl"};if(user)args.emplace_back("--user");args.insert(args.end(),{"--failed","--no-legend","--no-pager","--plain","--full"});auto r=captureDiagnosticInspection(args,user);return r?failedUnitDetails(*r):"unavailable (no successful capture)";}
std::string setting(const char* channel,const char* key){auto r=captureDiagnosticInspection({"/usr/bin/xfconf-query","-c",channel,"-p",key},true);if(!r)return "unknown";auto v=trim(*r);if(v=="true"||v=="false")return std::string(v);return "present (value withheld)";}
}
std::string failedUnitDetails(std::string_view data){
    if(data.size()>256u*1024u||data.find('\0')!=data.npos)return "unavailable or capped";
    std::set<std::string> units;unsigned invalid=0,rows=0;bool capped=false;
    while(!data.empty()){
        auto row=trim(next(data));if(row.empty())continue;if(++rows>256){capped=true;break;}
        std::istringstream in{std::string(row)};std::string name,load,active,sub;
        if(!(in>>name>>load>>active>>sub)||name.empty()||name.size()>128||name.front()=='-'||active!="failed"||!std::all_of(name.begin(),name.end(),[](unsigned char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||std::string_view("._:@-").find(c)!=std::string_view::npos;})){++invalid;continue;}
        const auto dot=name.rfind('.');if(dot==name.npos||dot==0){++invalid;continue;}
        const std::string_view suffix=std::string_view(name).substr(dot);constexpr std::string_view types[]={".service",".mount",".socket",".timer",".target",".path",".device",".scope",".slice",".swap",".automount"};
        if(std::find(std::begin(types),std::end(types),suffix)==std::end(types)){++invalid;continue;}
        units.insert(name);
    }
    std::ostringstream out;out<<units.size()<<" recognized failed units";if(!units.empty()){out<<"; local identifiers: ";unsigned shown=0;for(const auto& u:units){if(shown>=32){out<<"; additional identifiers omitted";break;}if(shown++)out<<", ";out<<u;}}
    if(invalid||capped)out<<"; partial: "<<invalid<<" unrecognized rows"<<(capped?"; row limit reached":"");
    return out.str();
}
void inspectTuningConfig(TuningCandidates& c,std::string_view data){if(data.size()>32768||data.find('\0')!=data.npos||c.files>=256){c.partial=true;return;}++c.files;unsigned lines=0;while(!data.empty()){auto row=trim(next(data));if(++lines>4096){c.partial=true;return;}if(row.empty()||row.front()=='#'||row.front()==';')continue;auto sep=row.find('=');if(sep==row.npos)continue;auto key=trim(row.substr(0,sep));if(!key.empty()&&key.front()=='-')key.remove_prefix(1);auto v=trim(row.substr(sep+1));auto comment=v.find_first_of("#;");if(comment!=v.npos)v=trim(v.substr(0,comment));for(std::size_t i=0;i<keys.size();++i){std::string slash(keys[i]);std::replace(slash.begin(),slash.end(),'.','/');if(key!=keys[i]&&key!=slash)continue;auto number=parseTuningNumber(v,maxima[i]);if(!number||c.values[i].size()>=32)c.partial=true;else c.values[i].insert(*number);}}}
std::string tuningConflictReport(const TuningCandidates& c,const std::array<std::optional<unsigned>,8>& current){std::ostringstream o;o<<"Optimization configuration candidates ("<<c.files<<" files; "<<(c.partial?"partial":"bounded scan")<<"). Definitions can be shadowed; effective values are read separately.\n";for(std::size_t i=0;i<keys.size();++i){o<<keys[i]<<" effective "<<(current[i]?std::to_string(*current[i]):"unknown");if(c.values[i].size()>1)o<<"; conflicting candidates";if(!c.values[i].empty()){o<<":";unsigned count=0;for(auto n:c.values[i]){if(count++==6){o<<" ...";break;}o<<' '<<n;}}o<<'\n';}o<<"Do not consolidate or change settings until storage is safe and a workload baseline is measured.\n";return o.str();}
std::vector<PackageAuditRow> selectedPackageAudit(std::string_view data){std::vector<PackageAuditRow> out;if(data.size()>262144||data.find('\0')!=data.npos)return out;std::set<std::pair<std::string,std::string>> seen;while(!data.empty()){auto row=next(data);std::array<std::string_view,4> fields{};bool ok=true;for(unsigned i=0;i<3;++i){auto p=row.find('\t');if(p==row.npos){ok=false;break;}fields[i]=row.substr(0,p);row.remove_prefix(p+1);}if(!ok)continue;fields[3]=trim(row);if(fields[3]!="ii"&&fields[3]!="hi")continue;if(std::find(packages.begin(),packages.end(),fields[0])==packages.end()||!token(fields[1])||fields[2].empty()||fields[2].size()>32||fields[2].front()<'a'||fields[2].front()>'z'||!std::all_of(fields[2].begin(),fields[2].end(),[](unsigned char c){return (c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-';}))continue;std::string name(fields[0]),arch(fields[2]);if(!seen.emplace(name,arch).second)continue;if(out.size()>=64)break;out.push_back({name,std::string(fields[1]),arch,fields[3]=="hi"});}return out;}
void observeUsbPower(UsbPowerEvidence& e,std::string_view policy,std::string_view runtime){
    if(e.devices>=128){e.partial=true;return;}++e.devices;policy=trim(policy);runtime=trim(runtime);
    if(policy=="on")++e.forcedOn;else if(policy=="auto")++e.automatic;else ++e.unknownPolicy;
    if(runtime=="active")++e.active;else if(runtime=="suspended")++e.suspended;else ++e.unknownRuntime;
}
std::string usbPowerEvidenceReport(const UsbPowerEvidence& e){std::ostringstream o;o<<"USB runtime power evidence: "<<e.devices<<" device rows; forced on "<<e.forcedOn<<", auto "<<e.automatic<<", unknown policy "<<e.unknownPolicy<<"; active "<<e.active<<", suspended "<<e.suspended<<", unknown runtime "<<e.unknownRuntime<<". "<<(e.partial?"Partial or unavailable. ":"Bounded snapshot. ")<<"Suspension alone is not a fault. Compare device and symptom before changing power settings.\n";return o.str();}
std::string liveUsbPowerReport(){
    UsbPowerEvidence evidence;std::error_code ec;unsigned scanned=0;
    fs::directory_iterator i("/sys/bus/usb/devices",ec),end;if(ec)evidence.partial=true;
    for(;!ec&&i!=end;i.increment(ec)){if(++scanned>512){evidence.partial=true;break;}
        // Device rows have both IDs; interfaces generally do not. Do not emit names or serials.
        auto vid=bounded(i->path()/"idVendor",16),pid=bounded(i->path()/"idProduct",16);if(!vid||!pid)continue;
        auto valid=[](std::string_view v){v=trim(v);return v.size()==4&&std::all_of(v.begin(),v.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f')||(c>='A'&&c<='F');});};
        if(!valid(*vid)||!valid(*pid)){evidence.partial=true;continue;}
        auto policy=bounded(i->path()/"power/control",32),status=bounded(i->path()/"power/runtime_status",32);
        observeUsbPower(evidence,policy.value_or(""),status.value_or(""));
    }if(ec)evidence.partial=true;
    if(!evidence.devices)evidence.partial=true;
    return usbPowerEvidenceReport(evidence);
}
std::string sourceDerivedAudit(){if(!getuid()||getuid()!=geteuid()||getgid()!=getegid())return "Extended source audit unavailable: ordinary account required.\n";std::ostringstream o;o<<"SOURCE-DERIVED SYSTEM AUDIT (read-only; no scripts executed)\n";TuningCandidates c;unsigned scanned=0;for(const auto* p:{"/usr/lib/sysctl.d","/usr/local/lib/sysctl.d","/run/sysctl.d","/etc/sysctl.d"})collectDir(c,p,scanned);if(state("/etc/sysctl.conf")!="absent"){auto d=bounded("/etc/sysctl.conf",32768);if(d)inspectTuningConfig(c,*d);else c.partial=true;}std::array<std::optional<unsigned>,8> current;for(std::size_t i=0;i<keys.size();++i){std::string path(keys[i]);std::replace(path.begin(),path.end(),'.','/');auto d=bounded("/proc/sys/"+path,128);if(d)current[i]=parseTuningNumber(*d,maxima[i]);}o<<tuningConflictReport(c,current);
    auto raw=captureDiagnosticInspection({"/usr/bin/dpkg-query","-W","-f=${Package}\\t${Version}\\t${Architecture}\\t${db:Status-Abbrev}\\n"});auto rows=raw?selectedPackageAudit(*raw):std::vector<PackageAuditRow>{};o<<"Selected package inventory: "<<(raw?std::to_string(rows.size())+" recognized installed architecture rows":"unavailable or capped")<<".\n";std::vector<std::string> verify{"/usr/bin/dpkg","--verify"};for(const auto& row:rows){if(row.held)o<<"Held: "<<row.name<<":"<<row.architecture<<" "<<row.version<<"; review security and compatibility; no automatic unhold.\n";if(row.name=="libinput10"||row.name=="xfce4-settings"||row.name=="xfwm4"||row.name=="thunar"||row.name=="xserver-xorg-input-libinput"||row.name=="libinput-bin")verify.push_back(row.name+":"+row.architecture);}if(verify.size()>2){auto result=captureDiagnosticInspection(verify);o<<"Selected package local checksum verification: ";if(!result)o<<"unavailable or capped";else if(result->empty())o<<"no discrepancies in captured stdout for covered metadata";else o<<"discrepancies or warnings in stdout; inspect locally before reinstall";o<<". Not an authenticity or malware scan.\n";}else o<<"Package verification not attempted; no eligible inventory.\n";
    o<<"System services: "<<unitSummary(false)<<". User services: "<<unitSummary(true)<<".\n";o<<"XFWM compositor: "<<setting("xfwm4","/general/use_compositing")<<"; GTK theme: "<<setting("xsettings","/Net/ThemeName")<<"; Thunar thumbnails: "<<setting("thunar","/misc-thumbnail-mode")<<". Compare stock theme and compositor one at a time; no reset.\n";
    o<<"Legacy weekly maintenance script: "<<state("/usr/local/bin/weekly_maintenance.sh")<<"; zram config: "<<state("/etc/default/zramswap")<<"; TLP config: "<<state("/etc/tlp.conf")<<". Presence is not activation.\n";
    o<<"No automatic service restart/disable, kernel purge, browser downgrade, global Wine kill, cache sweep or security weakening. SMART, actual application profiles and scheduler semantics require separate review.\n";return o.str();}
}
