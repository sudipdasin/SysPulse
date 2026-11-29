// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/update_schedule.hpp"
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
bool validMarker(int dir){
    Fd fd(openat(dir,name,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC));struct stat st{};
    if(fd.n<0||fstat(fd.n,&st)||!S_ISREG(st.st_mode)||st.st_uid!=getuid()||st.st_nlink!=1||(st.st_mode&0777)!=0600||st.st_size!=sizeof(value)-1)return false;
    char bytes[sizeof(value)]{};ssize_t n;do{n=read(fd.n,bytes,sizeof bytes);}while(n<0&&errno==EINTR);
    return n==static_cast<ssize_t>(sizeof(value)-1)&&std::memcmp(bytes,value,sizeof(value)-1)==0;
}
}
bool automaticUpdateEnabled(){Fd home(accountHome());return home.n>=0&&validMarker(home.n);}
bool setAutomaticUpdateEnabled(bool enabled){
    Fd home(accountHome());if(home.n<0)return false;
    if(enabled){
        if(validMarker(home.n))return true;
        Fd fd(openat(home.n,name,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600));if(fd.n<0)return false;
        if(fchmod(fd.n,0600)||write(fd.n,value,sizeof(value)-1)!=static_cast<ssize_t>(sizeof(value)-1)||fsync(fd.n)||fsync(home.n)){
            unlinkat(home.n,name,0);return false;
        }
        return validMarker(home.n);
    }
    // Never follow a link or delete an unexpected pre-existing object.
    struct stat st{};if(fstatat(home.n,name,&st,AT_SYMLINK_NOFOLLOW))return errno==ENOENT;
    if(!validMarker(home.n)||unlinkat(home.n,name,0))return false;
    return fsync(home.n)==0;
}
}
