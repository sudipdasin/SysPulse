// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/usb_recovery.hpp"
#include "syspulse/native/autonomous_repair.hpp"
#include "syspulse/native/apt_plan.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <cerrno>
#include <dirent.h>
#include <fcntl.h>
#include <linux/magic.h>
#include <openssl/sha.h>
#include <sstream>
#include <sys/stat.h>
#include <sys/vfs.h>
#include <unistd.h>
namespace syspulse::native {
namespace {
struct Fd {int fd;explicit Fd(int f=-1):fd(f){}~Fd(){if(fd>=0)close(fd);} Fd(const Fd&)=delete;Fd& operator=(const Fd&)=delete;};
bool sysfs(int fd){struct statfs st{};return fd>=0&&!fstatfs(fd,&st)&&st.f_type==SYSFS_MAGIC;}
std::optional<std::string> val(int fd,const char* name){Fd f(openat(fd,name,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK));if(!sysfs(f.fd))return {};struct stat st{};if(fstat(f.fd,&st)||!S_ISREG(st.st_mode)||st.st_uid!=0)return {};std::array<char,128>b{};auto n=read(f.fd,b.data(),b.size());if(n<2||n>=static_cast<ssize_t>(b.size())||b[n-1]!='\n')return {};std::string s(b.data(),static_cast<std::size_t>(n-1));if(s.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ -._")!=s.npos)return {};auto a=s.find_first_not_of(' '),z=s.find_last_not_of(' ');if(a==s.npos)return {};return s.substr(a,z-a+1);}
std::optional<unsigned> number(std::string_view s){unsigned v{};auto r=std::from_chars(s.data(),s.data()+s.size(),v);if(s.empty()||r.ec!=std::errc{}||r.ptr!=s.data()+s.size()||!v||v>255)return {};return v;}
std::string digest(std::string_view s){std::array<unsigned char,SHA256_DIGEST_LENGTH> d{};SHA256(reinterpret_cast<const unsigned char*>(s.data()),s.size(),d.data());std::string r;for(auto x:d){r+="0123456789abcdef"[x>>4];r+="0123456789abcdef"[x&15];}return r;}
std::optional<std::string> boot(){Fd f(open("/proc/sys/kernel/random/boot_id",O_RDONLY|O_NOFOLLOW|O_CLOEXEC));std::array<char,38>b{};if(f.fd<0||read(f.fd,b.data(),b.size())!=37||b[36]!='\n')return {};std::string s(b.data(),36);for(unsigned i=0;i<36;++i)if(i==8||i==13||i==18||i==23){if(s[i]!='-')return {};}else if(std::string_view("0123456789abcdef").find(s[i])==std::string_view::npos)return {};return s;}
std::optional<UsbPowerState> snapshot(int dir,std::string_view id){
 if(!sysfs(dir)||!validUsbPort(id))return {};
 struct stat ds{};if(fstat(dir,&ds)||!S_ISDIR(ds.st_mode)||ds.st_uid!=0)return {};
 auto bid=boot();if(!bid)return {};
 std::string material=*bid+":"+std::string(id)+":"+std::to_string(ds.st_dev)+":"+std::to_string(ds.st_ino);
 for(auto field:{"idVendor","idProduct","bcdDevice","busnum","devnum","bConfigurationValue","bDeviceClass","bNumConfigurations","bNumInterfaces","authorized"}){auto v=val(dir,field);if(!v)return {};material+=":"+*v;}
 auto dc=val(dir,"bDeviceClass"),nc=val(dir,"bNumConfigurations"),ni=val(dir,"bNumInterfaces"),au=val(dir,"authorized");if(!dc||!nc||!ni||au!=std::optional<std::string>("1"))return {};
 auto configs=number(*nc),count=number(*ni);if(!configs||!count||*count>16)return {};
 // A direct USB device directory contains only its active interface directories.
 Fd listing(openat(dir,".",O_RDONLY|O_DIRECTORY|O_CLOEXEC));if(listing.fd<0)return {};DIR* dp=fdopendir(listing.fd);if(!dp)return {};listing.fd=-1;
 std::vector<std::string> names;const std::string prefix=std::string(id)+":";bool good=true;unsigned entries=0;
 for(;;){errno=0;auto* e=readdir(dp);if(!e){if(errno)good=false;break;}if(++entries>512){good=false;break;}std::string n=e->d_name;if(n.rfind(prefix,0)==0)names.push_back(n);}
 closedir(dp);if(!good||names.size()!=*count)return {};std::sort(names.begin(),names.end());
 Fd stock(open("/sys/bus/usb/drivers/usbhid",O_RDONLY|O_DIRECTORY|O_CLOEXEC));struct stat expected{};if(!sysfs(stock.fd)||fstat(stock.fd,&expected))return {};
 std::vector<std::string> classes;bool bootInput=false;
 for(const auto& name:names){auto suffix=std::string_view(name).substr(prefix.size());auto dot=suffix.find('.');if(dot==suffix.npos||suffix.find_first_not_of("0123456789.")!=suffix.npos||dot==0||dot+1==suffix.size()||suffix.find('.',dot+1)!=suffix.npos)return {};
  Fd interface(openat(dir,name.c_str(),O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW));if(!sysfs(interface.fd))return {};struct stat is{};if(fstat(interface.fd,&is)||is.st_uid!=0)return {};
  auto cls=val(interface.fd,"bInterfaceClass"),sub=val(interface.fd,"bInterfaceSubClass"),protocol=val(interface.fd,"bInterfaceProtocol");if(!cls||!sub||!protocol)return {};classes.push_back(*cls);if(*cls=="03"&&*sub=="01"&&(*protocol=="01"||*protocol=="02"))bootInput=true;
  Fd driver(openat(interface.fd,"driver",O_RDONLY|O_DIRECTORY|O_CLOEXEC));struct stat actual{};if(!sysfs(driver.fd)||fstat(driver.fd,&actual)||actual.st_dev!=expected.st_dev||actual.st_ino!=expected.st_ino)return {};
  material+=":"+name+":"+std::to_string(is.st_ino)+":"+*cls+":"+*sub+":"+*protocol;
 }
 if(!usbHidOnly(*dc,*configs,*count,classes,bootInput))return {};
 Fd power(openat(dir,"power",O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));if(!sysfs(power.fd))return {};auto mode=val(power.fd,"control");if(!mode||(*mode!="auto"&&*mode!="on"))return {};
 return UsbPowerState{std::string(id),digest(material),*mode};
}
int device(std::string_view id){if(!validUsbPort(id))return -1;return open(("/sys/bus/usb/devices/"+std::string(id)).c_str(),O_RDONLY|O_DIRECTORY|O_CLOEXEC);}
bool sameIdentity(const UsbPowerState& a,const UsbPowerState& b){return a.id==b.id&&a.identity==b.identity;}
}
bool validUsbPort(std::string_view s){if(s.empty()||s.size()>48)return false;auto dash=s.find('-');if(dash==s.npos||s.front()=='0'||!number(s.substr(0,dash)))return false;s.remove_prefix(dash+1);unsigned parts=0;while(!s.empty()){auto dot=s.find('.');auto part=s.substr(0,dot);if(!number(part)||part.front()=='0'||++parts>7)return false;if(dot==s.npos)return true;s.remove_prefix(dot+1);}return false;}
bool usbHidOnly(std::string_view dc,unsigned configurations,unsigned expected,const std::vector<std::string>& interfaces,bool bootInput){return bootInput&&(dc=="00"||dc=="03")&&configurations==1&&expected>0&&expected<=16&&interfaces.size()==expected&&std::all_of(interfaces.begin(),interfaces.end(),[](const auto& s){return s=="03";});}
std::optional<UsbPowerState> readUsbPower(std::string_view id){Fd dir(device(id));return snapshot(dir.fd,id);}
std::optional<std::string> usbPowerToken(const UsbPowerState& s,std::string_view target){if(!validUsbPort(s.id)||!validPlanToken(s.identity)||!((s.mode=="auto"&&target=="on")||(s.mode=="on"&&target=="auto")))return {};return s.id+":"+s.identity+":"+std::string(target);}
bool validUsbPowerToken(std::string_view s){auto a=s.find(':'),b=s.rfind(':');return a!=s.npos&&b>a&&validUsbPort(s.substr(0,a))&&validPlanToken(s.substr(a+1,b-a-1))&&(s.substr(b+1)=="on"||s.substr(b+1)=="auto");}
Result recoverUsbPower(std::string_view token){
 auto fail=[](const char* s){return Result{125,false,s};};if(getuid()!=0||geteuid()!=0||getgid()!=getegid()||!validUsbPowerToken(token)||!autonomousStorageSafe())return fail("USB power trial refused: authority or storage evidence unavailable.");
 auto colon=token.find(':');auto id=token.substr(0,colon),target=token.substr(token.rfind(':')+1);Fd dir(device(id));auto before=snapshot(dir.fd,id);if(!before||usbPowerToken(*before,target)!=std::optional<std::string>(std::string(token)))return fail("USB device identity or setting changed.");
 Fd power(openat(dir.fd,"power",O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));if(!sysfs(power.fd))return fail("USB power directory unavailable.");
 Fd control(openat(power.fd,"control",O_WRONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK));struct stat st{};if(!sysfs(control.fd)||fstat(control.fd,&st)||!S_ISREG(st.st_mode)||st.st_uid!=0)return fail("USB power attribute unavailable.");
 if(!autonomousStorageSafe()||snapshot(dir.fd,id)!=before||readUsbPower(id)!=before)return fail("USB evidence changed before write.");
 const std::string value=std::string(target)+"\n";if(write(control.fd,value.data(),value.size())!=static_cast<ssize_t>(value.size()))return fail("USB power write uncertain; do not retry automatically.");
 auto after=snapshot(dir.fd,id);if(!after||!sameIdentity(*before,*after)||after->mode!=target||readUsbPower(id)!=after)return fail("USB power read-back uncertain; preserve recovery record.");
 return {0,false,"USB power setting read back; device function not proven."};
}
std::string usbPowerInventory(){std::ostringstream out;out<<"USB HID power recovery (read-only; no serial numbers):\n";DIR* d=opendir("/sys/bus/usb/devices");if(!d){out<<"USB topology unavailable; no device eligible.\n";return out.str();}unsigned n=0,eligible=0;for(;;){errno=0;auto* e=readdir(d);if(!e){if(errno)out<<"Topology read incomplete.\n";break;}if(++n>512){out<<"Topology limit reached; incomplete.\n";break;}if(!validUsbPort(e->d_name))continue;auto s=readUsbPower(e->d_name);if(s){++eligible;out<<s->id<<" power/control="<<s->mode<<"; HID-only stock usbhid, boot keyboard/mouse interface.\n";}}closedir(d);if(!eligible)out<<"No eligible HID-only device established; not proof of hardware health.\n";return out.str();}
int executeUsbPowerTrial(const UsbPowerState& before,std::string_view target,std::istream& in,std::ostream& out,const UsbTrialServices& s){try{
 auto token=usbPowerToken(before,target);if(!token||!s.safe()||s.read()!=std::optional<UsbPowerState>(before)){out<<"USB evidence incomplete or stale; no change.\n";return 1;}
 out<<"Selected USB port "<<before.id<<". Runtime power control "<<before.mode<<" -> "<<target<<". HID-only trial; not a reset, driver reload or hardware-fault proof. May increase power consumption. Keep another input method available. Type "<<(target=="on"?"TRIAL":"RESTORE")<<" to authorize once: "<<std::flush;
 for(char c:target=="on"?std::string_view("TRIAL\n"):std::string_view("RESTORE\n"))if(in.get()!=c){out<<"Cancelled; no change.\n";return 1;}
 if(!s.safe()||s.read()!=std::optional<UsbPowerState>(before)||!s.intent()||!s.safe()||s.read()!=std::optional<UsbPowerState>(before)){out<<"USB review/intent changed; no mutation; preserve any recovery record.\n";return 1;}
 if(!s.apply(*token)){out<<"USB setting change failed or uncertain; do not retry automatically.\n";return 1;}
 auto expected=before;expected.mode=target;auto a=s.read();s.wait();auto b=s.read();if(a!=std::optional<UsbPowerState>(expected)||b!=a||!s.safe()){out<<"USB setting not independently verified; preserve recovery record.\n";return 1;}
 out<<"USB setting independently verified twice; retest physical symptom.\n";return 0;
 }catch(...){out<<"USB trial interrupted; preserve recovery record.\n";return 1;}}
}
