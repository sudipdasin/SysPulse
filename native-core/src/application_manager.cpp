// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/application_manager.hpp"
#include "syspulse/native/archive_admission.hpp"
#include "syspulse/native/admin_session.hpp"
#include "syspulse/native/backup_policy.hpp"
#include "evidence_file.hpp"
#include <openssl/sha.h>
#include <algorithm>
#include <array>
#include <cerrno>
#include <dirent.h>
#include <memory>
#include <iostream>
#include <sstream>
#include <pwd.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
namespace syspulse::native {
namespace {
constexpr char pkg[]="syspulse-native-preview";
constexpr char dpkg[]="/usr/bin/dpkg";
constexpr char query[]="/usr/bin/dpkg-query";
constexpr char apt[]="/usr/bin/apt-get";
bool ordinary(){return getuid()!=0&&getuid()==geteuid()&&getgid()==getegid();}
bool ascii(std::string_view s){return std::all_of(s.begin(),s.end(),[](unsigned char c){return c>=32&&c<127;});}
std::string hexDigest(std::string_view s){std::array<unsigned char,32>d{};SHA256(reinterpret_cast<const unsigned char*>(s.data()),s.size(),d.data());std::string h;for(auto b:d){h+="0123456789abcdef"[b>>4];h+="0123456789abcdef"[b&15];}return h;}
std::optional<std::string> read(std::vector<std::string> args){return captureUpdateInspection(std::move(args),12);}
// Advisory process check at both review boundaries; dpkg retains its own transaction locks.
// We do not terminate desktop clients or try to race a running privileged operation.
bool packageProcessesIdle(){
 DIR* proc=opendir("/proc");if(!proc)return false;bool idle=true;unsigned seen=0;
 while(auto* e=readdir(proc)){std::string_view n(e->d_name);if(n.empty()||!std::all_of(n.begin(),n.end(),[](char c){return c>='0'&&c<='9';}))continue;if(++seen>100000){idle=false;break;}if(n==std::to_string(getpid()))continue;
  std::array<char,4096> p{};const auto path="/proc/"+std::string(n)+"/exe";const auto len=readlink(path.c_str(),p.data(),p.size());if(len<=0)continue;
  const std::string_view exe(p.data(),static_cast<std::size_t>(len));for(auto exact:{"/usr/bin/syspulse-native-preview","/usr/bin/syspulse-native-inspect","/usr/bin/syspulse-native-sample","/usr/bin/syspulse-native-admin-session","/usr/bin/syspulse-native-package-helper","/usr/bin/syspulse-native-memory-helper","/usr/bin/syspulse-native-update-helper"})if(exe==exact||exe==std::string(exact)+" (deleted)"){idle=false;break;}if(!idle)break;
 }
 closedir(proc);return idle;
}
std::optional<std::string> accountHome(){struct passwd p{},*found=nullptr;std::array<char,16384>b{};if(!ordinary()||getpwuid_r(getuid(),&p,b.data(),b.size(),&found)||!found||!p.pw_dir||p.pw_dir[0]!='/')return {};return std::string(p.pw_dir);}
std::string candidates(const std::vector<std::string>& paths){std::ostringstream out;auto home=accountHome();if(!home)return "Account home unavailable.\n";for(const auto& p:paths){auto fd=evidence_file::openPath(*home+p,true);if(fd.n<0)fd=evidence_file::openPath(*home+p,false);struct stat st{};if(fd.n>=0&&!fstat(fd.n,&st)&&st.st_uid==getuid()&&(S_ISDIR(st.st_mode)||S_ISREG(st.st_mode)))out<<"~"<<p<<" | "<<(S_ISDIR(st.st_mode)?"directory (contents not inspected)":"file")<<" | preserve or review manually\n";}return out.str().empty()?"No admitted exact-path candidates found (not exhaustive).\n":out.str();}
}
bool validApplicationPackage(std::string_view n){if(n.size()<2||n.size()>128||!((n.front()>='a'&&n.front()<='z')||(n.front()>='0'&&n.front()<='9')))return false;const auto colon=n.find(':');auto name=n.substr(0,colon);if(name.size()<2||name.back()=='+'||name.back()=='-'||!std::all_of(name.begin(),name.end(),[](unsigned char c){return (c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='+'||c=='-'||c=='.';}))return false;if(colon!=n.npos){auto a=n.substr(colon+1);if(a.empty()||a.size()>24||a.front()=='-'||!std::all_of(a.begin(),a.end(),[](unsigned char c){return (c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-';}))return false;}return true;}
std::optional<std::string> selfRemovalToken(std::string_view mode,std::string_view state,std::string_view simulation){
 if((mode!="self-remove"&&mode!="self-purge")||state.empty()||state.size()>512||simulation.size()>65536||simulation.find('\0')!=simulation.npos)return {};
 // State is a single dpkg-query line. Do not approve an uninstalled or broken package.
 if(state.back()!='\n')return {};
 state.remove_suffix(1);const auto tab=state.find('\t');if(tab==state.npos||tab+1==state.size()||!ascii(state.substr(0,tab))||!ascii(state.substr(tab+1)))return {};
 const bool installed=state.rfind("install ok installed\t",0)==0;
 const bool residual=state.rfind("deinstall ok config-files\t",0)==0;
 if(!installed&&!(mode=="self-purge"&&residual))return {};
 std::istringstream in{std::string(simulation)};std::string line,action;unsigned count=0;
 while(std::getline(in,line)){if(++count>512||line.size()>1024||line.rfind("E:",0)==0||line.rfind("Inst ",0)==0||line.rfind("Conf ",0)==0)return {};
  if(line.rfind("Remv ",0)==0||line.rfind("Purg ",0)==0){if(!action.empty()||!ascii(line)||line.rfind(mode=="self-purge"?"Purg ":"Remv ",0)!=0)return {};std::istringstream row(line);std::string op,name;row>>op>>name;if(name!=pkg&&name!=std::string(pkg)+":amd64")return {};action=line;}}
 if(action.empty())return {};
 return hexDigest(std::string(mode)+"\n"+std::string(state)+"\n"+action+"\n");
}
std::optional<std::string> currentSelfRemovalToken(std::string_view mode){if(mode!="self-remove"&&mode!="self-purge")return {};auto state=read({query,"-W","-f=${Status}\t${Version}\n",pkg});auto sim=read({apt,"-s","-o","APT::Get::AutomaticRemove=false",mode=="self-purge"?"purge":"remove",pkg});return state&&sim?selfRemovalToken(mode,*state,*sim):std::nullopt;}
std::string applicationInventory(){if(!ordinary())return "Ordinary desktop account required.\n";auto data=read({query,"-W","-f=${db:Status-Abbrev}\t${binary:Package}\t${Version}\n"});if(!data)return "Package inventory unavailable or output limit exceeded.\n";std::istringstream in(*data);std::ostringstream out;std::string s;unsigned installed=0,residual=0,other=0;std::vector<std::string> rows;
 while(std::getline(in,s)){if(s.size()<5||s.size()>512||s[3]!='\t')continue;if(s[1]=='i'&&s[2]==' '){++installed;}else if(s[1]=='c'&&s[2]==' '){++residual;if(rows.size()<150)rows.push_back(s.substr(4));}else ++other;}
 out<<"APPLICATION MANAGEMENT / APT\nInstalled: "<<installed<<" | residual configuration: "<<residual<<" | other state: "<<other<<"\n\nResidual package configurations (up to 150):\n";for(const auto& row:rows)out<<row<<'\n';if(adminTrustedExecutable("/usr/bin/flatpak")){auto flat=captureDiagnosticInspection({"/usr/bin/flatpak","list","--app","--columns=application,version,installation"},true);out<<"\nFlatpak applications (bounded):\n"<<(flat?flat->substr(0,16000):"Unavailable")<<'\n';}else out<<"\nFlatpak not installed.\n";out<<"\nUse Add/remove programs for searchable package list and authenticated distribution operations. Residual configs are not personal files. No changes performed.\n";return out.str();}
std::string applicationReview(std::string_view name){if(!ordinary()||!validApplicationPackage(name))return "Rejected: enter an exact Debian binary package name.\n";std::string n(name);auto info=read({query,"-W","-f=${binary:Package}\n${Status}\n${Version}\n${Installed-Size}\n${Essential}\n${Protected}\n${Conffiles}\n",n});if(!info){auto policy=read({"/usr/bin/apt-cache","policy",n});auto plan=read({apt,"-s","--no-remove","--no-install-recommends","install",n});return "INSTALL REVIEW — "+n+"\nLocal repository metadata:\n"+(policy?policy->substr(0,12000):"Unavailable")+"\nAPT installation simulation (no removals):\n"+(plan?plan->substr(0,16000):"Unavailable")+"\nUse the authenticated distribution manager to review and install.\n";}auto files=read({query,"-L",n});auto plan=read({apt,"-s","-o","APT::Get::AutomaticRemove=false","purge",n});auto base=n.substr(0,n.find(':'));std::ostringstream out;out<<"PACKAGE REVIEW — "<<n<<"\nName / status / version / installed KiB / essential / protected / conffiles:\n"<<*info<<"\nRegistered paths (bounded):\n"<<(files?files->substr(0,16000):"Unavailable")<<"\nAPT purge simulation (may include dependent packages; review, do not execute automatically):\n"<<(plan?plan->substr(0,16000):"Unavailable")<<"\nPossible exact-name user data, not ownership proof:\n"<<candidates({"/.cache/"+base,"/.config/"+base,"/.local/share/"+base,"/.local/state/"+base})<<"Never delete shared paths or infer ownership from a substring. Personal data retained.\n";return out.str();}
std::string applicationDependencyReview(){if(!ordinary())return "Ordinary account required.\n";auto plan=read({apt,"-s","autoremove"});auto cache=read({apt,"-s","-o","Debug::NoLocking=true","autoclean"});return "UNUSED DEPENDENCIES AND PACKAGE CACHE — REVIEW ONLY\nAPT autoremove simulation:\n"+(plan?plan->substr(0,32000):"Unavailable")+"\nAPT autoclean simulation:\n"+(cache?cache->substr(0,12000):"Unavailable")+"\nNever remove these automatically; review kernel, desktop and recovery dependencies separately in the distribution manager.\n";}
std::string selfApplicationLeftovers(){if(!ordinary())return "Ordinary account required.\n";return "SYSPULSE RETAINED USER STATE — REVIEW ONLY\nExact known names; no file contents read. Preserve recovery receipts, backups, preferences and credentials by default.\n"+candidates({"/.syspulse-adaptive-ai","/.syspulse-native-appearance","/.syspulse-native-auto-update","/.syspulse-native-history","/.syspulse-native-public-research","/.syspulse-native-receipts","/.syspulse-native-scale","/.syspulse-package-recovery-v1","/.syspulse-pointer-recovery-v1","/.syspulse-keyboard-recovery-v1","/.syspulse-theme-recovery-v1","/.syspulse-storage-hold-v1","/.cache/.syspulse-quarantine","/.config/syspulse","/.local/share/syspulse","/.local/state/syspulse"})+"System recovery ledger and user backups are never automatically purged.\n";}
int applySelfRemoval(std::string_view mode,std::string_view token){
 if(getuid()!=0||geteuid()!=0||!adminTrustedExecutable(dpkg)||token.size()!=64)return 2;
 if(!packageProcessesIdle()){std::cerr<<"Close all SysPulse application and maintenance processes first. No changes.\n";return 4;}
 auto plan=currentSelfRemovalToken(mode);if(!plan||*plan!=token){std::cerr<<"Self-removal plan unavailable or changed. No package changes.\n";return 4;}
 SystemSnapshotGuard snapshot;if(!snapshot.create("self-uninstall")){std::cerr<<"Required pre-change restore point unavailable. No package changes.\n";return 4;}
 plan=currentSelfRemovalToken(mode);if(!plan||*plan!=token||!packageProcessesIdle()||!snapshot.beginMutation())return 4;
 std::cout<<snapshot.receipt<<"\nRemoving only the exact SysPulse package; no force flags, dependency cascade or autoremove.\n"<<std::flush;
 auto child=fork();if(child<0)return 5;if(child==0){char path[]="PATH=/usr/sbin:/usr/bin:/sbin:/bin",locale[]="LC_ALL=C",home[]="HOME=/root";char* env[]={path,locale,home,nullptr};const char* option=mode=="self-purge"?"--purge":"--remove";char* argv[]={const_cast<char*>(dpkg),const_cast<char*>(option),const_cast<char*>(pkg),nullptr};execve(dpkg,argv,env);_exit(127);}
 int status{};pid_t waited;do{waited=waitpid(child,&status,0);}while(waited<0&&errno==EINTR);bool ok=waited==child&&WIFEXITED(status)&&WEXITSTATUS(status)==0;
 auto state=read({query,"-W","-f=${binary:Package}\t${Status}\n"});if(!state)ok=false;
 if(state){std::istringstream rows(*state);std::string line;while(std::getline(rows,line)){auto tab=line.find('\t');if(tab==line.npos){ok=false;break;}auto name=line.substr(0,tab);if(name!=pkg&&name!=std::string(pkg)+":amd64")continue;auto statusText=line.substr(tab+1);if(statusText!="unknown ok not-installed"&&!(mode=="self-remove"&&statusText=="deinstall ok config-files"))ok=false;}}
 if(!snapshot.finishMutation(ok)){std::cerr<<"Removal outcome or recovery hold unresolved. Preserve previous DEB and restore point; inspect package status before retry.\n";return 5;}return 0;
}
}
