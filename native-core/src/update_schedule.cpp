// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/update_schedule.hpp"
#include "syspulse/native/appearance.hpp"
#include "private_preferences.hpp"
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <pwd.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
namespace syspulse::native {
namespace {
constexpr char name[]=".syspulse-native-auto-update";
constexpr char value[]="SPAUTO1\n";
struct Fd{int n;explicit Fd(int fd):n(fd){}~Fd(){if(n>=0)close(n);}Fd(const Fd&)=delete;Fd& operator=(const Fd&)=delete;};
int accountHome(){
    if(!getuid()||getuid()!=geteuid()||getgid()!=getegid())return -1;
    const auto* pw=getpwuid(getuid());if(!pw||!pw->pw_dir||pw->pw_dir[0]!='/')return -1;
    const std::string home(pw->pw_dir);Fd dir(open("/",O_RDONLY|O_DIRECTORY|O_CLOEXEC));if(dir.n<0||home.size()<2)return -1;
    for(std::size_t pos=1,depth=0;pos<home.size();++depth){
        if(depth>=128)return -1;
        const auto end=home.find('/',pos);const auto part=home.substr(pos,end==home.npos?home.npos:end-pos);
        if(part.empty()||part=="."||part=="..")return -1;
        const int next=openat(dir.n,part.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);if(next<0)return -1;
        close(dir.n);dir.n=next;if(end==home.npos)break;pos=end+1;
    }
    struct stat st{};if(fstat(dir.n,&st)||st.st_uid!=getuid()||(st.st_mode&0022))return -1;
    const int result=dir.n;dir.n=-1;return result;
}
std::optional<private_preferences::Record> marker(int dir){auto r=private_preferences::readRecord(dir,name,sizeof(value)-1,sizeof(value)-1);if(!r||r->bytes!=value)return {};return r;}
}
bool automaticUpdateEnabled(){Fd home(accountHome());return home.n>=0&&marker(home.n).has_value();}
bool setAutomaticUpdateEnabled(bool enabled){
    Fd home(accountHome());if(home.n<0)return false;
    Fd lock(lockPreferenceWrites(home.n));if(lock.n<0)return false;
    auto old=marker(home.n);
    if(enabled){if(old)return true;return private_preferences::publish(home.n,name,value,nullptr)&&marker(home.n).has_value();}
    if(!old){struct stat st{};return fstatat(home.n,name,&st,AT_SYMLINK_NOFOLLOW)<0&&errno==ENOENT;}
    if(!private_preferences::named(home.n,name,old->info)||unlinkat(home.n,name,0))return false;
    return fsync(home.n)==0;
}
}
