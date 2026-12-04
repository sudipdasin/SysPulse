// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/appearance.hpp"
#include "syspulse/native/gui_scale.hpp"
#include "private_preferences.hpp"
#include <fcntl.h>
#include <pwd.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <unistd.h>
#include <cerrno>
#include <string>
namespace syspulse::native {
namespace {
constexpr char name[]=".syspulse-native-appearance";
constexpr char scaleName[]=".syspulse-native-scale";
struct Fd{int n;explicit Fd(int f):n(f){}~Fd(){if(n>=0)close(n);}Fd(const Fd&)=delete;};
int home(){if(!getuid()||getuid()!=geteuid()||getgid()!=getegid())return -1;const auto* pw=getpwuid(getuid());if(!pw||!pw->pw_dir||pw->pw_dir[0]!='/')return -1;std::string path=pw->pw_dir;Fd fd(open("/",O_RDONLY|O_DIRECTORY|O_CLOEXEC));if(fd.n<0)return -1;for(std::size_t start=1;start<path.size();){auto end=path.find('/',start);auto part=path.substr(start,end==path.npos?path.npos:end-start);if(part.empty()||part=="."||part=="..")return -1;int next=openat(fd.n,part.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);if(next<0)return -1;close(fd.n);fd.n=next;if(end==path.npos)break;start=end+1;}struct stat st{};if(fstat(fd.n,&st)||st.st_uid!=getuid()||(st.st_mode&0022))return -1;const int n=fd.n;fd.n=-1;return n;}
std::optional<Appearance> readAt(int dir){auto r=private_preferences::readRecord(dir,name,8,8);return r?parseAppearance(r->bytes):std::nullopt;}
std::optional<int> readScaleAt(int dir){auto r=private_preferences::readRecord(dir,scaleName,10,11);return r?parseScalePreference(r->bytes):std::nullopt;}
template<class Parser> bool saveRecord(int dir,const char* leaf,std::string_view value,std::size_t min,std::size_t max,Parser parse){
    Fd lock(lockPreferenceWrites(dir));if(lock.n<0)return false;
    struct stat st{};if(fstatat(dir,leaf,&st,AT_SYMLINK_NOFOLLOW)==0){auto old=private_preferences::readRecord(dir,leaf,min,max);if(!old||!parse(old->bytes))return false;return private_preferences::publish(dir,leaf,value,&old->info);}
    if(errno!=ENOENT)return false;
    return private_preferences::publish(dir,leaf,value,nullptr);
}
}
int lockPreferenceWrites(int dir){
    if(dir<0||!getuid()||getuid()!=geteuid()||getgid()!=getegid())return -1;
    int fd=openat(dir,".syspulse-preferences.lock",O_RDWR|O_CREAT|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK,0600);
    if(fd<0)return -1;
    struct stat s{},named{};
    if(fstat(fd,&s)||!S_ISREG(s.st_mode)||s.st_uid!=getuid()||s.st_nlink!=1||(s.st_mode&07777)!=0600||flock(fd,LOCK_EX|LOCK_NB)||fstatat(dir,".syspulse-preferences.lock",&named,AT_SYMLINK_NOFOLLOW)||!private_preferences::same(s,named)){close(fd);return -1;}
    return fd;
}
std::optional<Appearance> parseAppearance(std::string_view v){if(v.size()!=8||v.substr(0,5)!="SPUI1"||v[5]<'0'||v[5]>'2'||(v[6]!='0'&&v[6]!='1')||v[7]!='\n')return {};return Appearance{static_cast<AppearanceTheme>(v[5]-'0'),v[6]=='1'};}
Appearance loadAppearance(){Fd dir(home());return dir.n>=0?readAt(dir.n).value_or(Appearance{}):Appearance{};}
bool saveAppearance(Appearance value){Fd dir(home());if(dir.n<0||static_cast<unsigned>(value.theme)>2)return false;const std::string text="SPUI1"+std::to_string(static_cast<unsigned>(value.theme))+(value.artwork?"1\n":"0\n");return saveRecord(dir.n,name,text,8,8,parseAppearance);}
int loadGuiScalePreference(){Fd dir(home());return dir.n>=0?readScaleAt(dir.n).value_or(0):0;}
bool saveGuiScalePreference(int value){if(value&&!parseGuiScale(std::to_string(value)))return false;Fd dir(home());if(dir.n<0)return false;const std::string text="SPUS1:"+(value?std::to_string(value):"AUTO")+"\n";return saveRecord(dir.n,scaleName,text,10,11,parseScalePreference);}
}
