// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/recovery_evidence.hpp"
#include "syspulse/native/backup.hpp"
#include <filesystem>
#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sstream>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <unistd.h>
namespace syspulse::native {
namespace {
const char* label(RecoveryArtifact a){switch(a){case RecoveryArtifact::Missing:return "missing";case RecoveryArtifact::Present:return "present";case RecoveryArtifact::Invalid:return "unexpected type/empty";default:return "unknown";}}
RecoveryArtifact artifact(const std::string& path,bool dir){struct stat st{};if(lstat(path.c_str(),&st)!=0)return errno==ENOENT?RecoveryArtifact::Missing:RecoveryArtifact::Unknown;if(S_ISLNK(st.st_mode))return RecoveryArtifact::Unknown;return (dir?S_ISDIR(st.st_mode):S_ISREG(st.st_mode)&&st.st_size>0)?RecoveryArtifact::Present:RecoveryArtifact::Invalid;}
std::optional<std::string> boundedRead(const char* path){int fd=open(path,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);if(fd<0)return {};std::string result;std::array<char,4096> b{};bool ok=true;for(;;){auto n=read(fd,b.data(),b.size());if(n<0&&errno==EINTR)continue;if(n<0||result.size()+static_cast<size_t>(n)>65536){ok=false;break;}if(!n)break;result.append(b.data(),static_cast<size_t>(n));}close(fd);return ok?std::optional<std::string>(result):std::nullopt;}
bool number(std::string_view s,unsigned& v,int base){auto r=std::from_chars(s.data(),s.data()+s.size(),v,base);return !s.empty()&&r.ec==std::errc{}&&r.ptr==s.data()+s.size();}
bool safeInterface(std::string_view s){return !s.empty()&&s.size()<IFNAMSIZ&&std::all_of(s.begin(),s.end(),[](unsigned char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='-'||c=='.'||c==':';});}
}
bool validKernelRelease(std::string_view v){return !v.empty()&&v.size()<=128&&v.front()>='0'&&v.front()<='9'&&v.find("..")==v.npos&&std::all_of(v.begin(),v.end(),[](unsigned char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='.'||c=='-'||c=='_'||c=='+';});}
std::string bootRecoveryReport(const BootRecoveryEvidence& e){std::ostringstream o;o<<"Boot artifact evidence for running kernel (not a bootability test): kernel "<<label(e.kernel)<<", initramfs "<<label(e.initrd)<<", module directory "<<label(e.modules)<<", GRUB config "<<label(e.grub)<<".\n";if(e.kernel!=RecoveryArtifact::Present||e.initrd!=RecoveryArtifact::Present||e.modules!=RecoveryArtifact::Present||e.grub!=RecoveryArtifact::Present)o<<"Boot recovery unresolved: verify boot mount, distro/kernel package ownership, backup and firmware mode from a recovery environment before any writes. Do not reinstall GRUB, regenerate initramfs or reboot automatically. Non-GRUB layouts may be intentional. A missing kernel/initramfs can be staged from a verified backup with --stage-boot-repair; no live boot writes. Use --rebuild-initramfs or --rebuild-driver-indexes for reviewed private recovery artifacts only; --build-grub-rescue assembles a reviewed ext4 recovery candidate, not an installed bootloader.\n";else o<<"Artifacts present; content, signatures, firmware and next boot remain unverified.\n";return o.str();}
std::optional<unsigned> ipv4DefaultRoutes(std::string_view raw){if(raw.empty()||raw.size()>65536||raw.back()!='\n'||raw.find('\0')!=raw.npos)return {};std::istringstream input{std::string(raw)};std::string row;if(!std::getline(input,row))return {};std::istringstream header(row);std::string name;for(auto expected:{"Iface","Destination","Gateway","Flags","RefCnt","Use","Metric","Mask","MTU","Window","IRTT"}){if(!(header>>name)||name!=expected)return {};}if(header>>name)return {};unsigned count=0,rows=0;while(std::getline(input,row)){if(++rows>512)return {};std::istringstream r(row);std::array<std::string,11> f;for(auto& s:f)if(!(r>>s))return {};if(r>>name||!safeInterface(f[0]))return {};unsigned d,g,flags,mask,n;if(f[1].size()!=8||f[2].size()!=8||f[7].size()!=8||!number(f[1],d,16)||!number(f[2],g,16)||!number(f[3],flags,16)||!number(f[7],mask,16))return {};for(unsigned i:{4u,5u,6u,8u,9u,10u})if(!number(f[i],n,10))return {};if(d==0&&mask==0&&(flags&1)&&!(flags&0x200)&&f[0]!="lo")++count;}return count;}
std::string recoveryEvidenceReport(){BootRecoveryEvidence boot;struct utsname u{};if(uname(&u)==0&&validKernelRelease(u.release)){std::string rel=u.release;boot.kernel=artifact("/boot/vmlinuz-"+rel,false);boot.initrd=artifact("/boot/initrd.img-"+rel,false);boot.modules=artifact("/lib/modules/"+rel,true);}boot.grub=artifact("/boot/grub/grub.cfg",false);std::ostringstream o;o<<bootRecoveryReport(boot);auto route=boundedRead("/proc/net/route");auto defaults=route?ipv4DefaultRoutes(*route):std::nullopt;unsigned ipv4=0,ipv6=0,seen=0;bool complete=false;struct ifaddrs* addresses=nullptr;if(getifaddrs(&addresses)==0){complete=true;for(auto p=addresses;p;p=p->ifa_next){if(++seen>1024){complete=false;break;}if(!p->ifa_addr||!(p->ifa_flags&IFF_UP)||(p->ifa_flags&IFF_LOOPBACK))continue;if(p->ifa_addr->sa_family==AF_INET){auto a=reinterpret_cast<const sockaddr_in*>(p->ifa_addr)->sin_addr.s_addr;if(a&&((ntohl(a)>>24)!=127))++ipv4;}if(p->ifa_addr->sa_family==AF_INET6){auto& a=reinterpret_cast<const sockaddr_in6*>(p->ifa_addr)->sin6_addr;if(!IN6_IS_ADDR_UNSPECIFIED(&a)&&!IN6_IS_ADDR_LOOPBACK(&a)&&!IN6_IS_ADDR_LINKLOCAL(&a))++ipv6;}}freeifaddrs(addresses);}o<<"Network functional evidence (local only): non-loopback UP IPv4 address rows "<<(complete?std::to_string(ipv4):"unknown")<<", non-link-local IPv6 address rows "<<(complete?std::to_string(ipv6):"unknown")<<", usable IPv4 default-route rows "<<(defaults?std::to_string(*defaults):"unknown")<<".\nDNS, IPv6 routing and external reachability unverified; no external probes or automatic network profile changes. A running service is not connectivity.\n";return o.str();}
int stageBootArtifact(const std::string& source,const std::string& staging,const std::string& kind,const std::string& release,const std::string& sha256,std::istream& in,std::ostream& out){
    const auto refuse=[&](const char* reason){out<<"REFUSED: "<<reason<<". No live boot operation authorized.\n";return 2;};
    if(!validKernelRelease(release)||(kind!="kernel"&&kind!="initramfs"))return refuse("unsupported artifact or kernel release");
    const auto leaf=(kind=="kernel"?"vmlinuz-":"initrd.img-")+release;
    const std::filesystem::path src(source),dir(staging);
    const auto dirName=dir.filename().string();
    // A named, ordinary-user private workspace only; never /boot or an in-place restore.
    if(!src.is_absolute()||src.filename()!=leaf||!dir.is_absolute()||dirName.rfind("SysPulse-boot-recovery-",0)!=0||dirName.size()<=std::string_view("SysPulse-boot-recovery-").size())return refuse("choose the matching backup filename and a private SysPulse-boot-recovery-NAME directory");
    if(source.size()>4096||staging.size()>4096||std::any_of(source.begin(),source.end(),[](unsigned char c){return c<32||c==127;})||std::any_of(staging.begin(),staging.end(),[](unsigned char c){return c<32||c==127;}))return refuse("invalid path");
    for(auto blocked:{"/boot","/efi","/etc","/usr","/lib","/lib64","/bin","/sbin","/dev","/proc","/sys"}){const std::string base(blocked);if(staging==base||staging.rfind(base+"/",0)==0)return refuse("system directory not a recovery workspace");}
    BackupReview review;auto plan=review.prepareVerified(source,(dir/leaf).string(),sha256);
    if(!plan)return refuse("backup identity, expected digest, destination absence or private workspace requirements not met");
    out<<"Stage missing "<<kind<<" for "<<release<<" from "<<plan->source<<" into "<<plan->destination<<" ("<<plan->bytes<<" bytes).\nExpected SHA256: "<<sha256<<"\nUse an independently authenticated backup digest and a healthy separate recovery disk. This stages a file only; does not validate bootability, install a bootloader, modify firmware or reboot. Type STAGE BOOT: "<<std::flush;
    for(char c:std::string_view("STAGE BOOT\n"))if(in.get()!=c){review.cancel();return refuse("not authorized");}
    const auto result=review.apply();out<<result.message<<'\n';
    if(!result.published||!result.durable||result.sha256!=sha256){out<<"Staging not verified; inspect any partial recovery workspace. Do not install or replay automatically.\n";return 1;}
    out<<"Staged artifact SHA256 verified: "<<result.sha256<<". Original untouched. Offline boot integration and boot test still required.\n";return 0;
}

}
