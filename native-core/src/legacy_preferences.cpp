// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/legacy_preferences.hpp"
#include "syspulse/native/appearance.hpp"
#include <array>
#include <cerrno>
#include <fcntl.h>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>
namespace syspulse::native {
namespace {
constexpr std::size_t limit=65536;
struct Fd { int n; explicit Fd(int v):n(v){} ~Fd(){if(n>=0)close(n);} Fd(const Fd&)=delete; };
std::string_view trim(std::string_view s){while(!s.empty()&&(s.front()==' '||s.front()=='\t'))s.remove_prefix(1);while(!s.empty()&&(s.back()==' '||s.back()=='\t'||s.back()=='\r'))s.remove_suffix(1);return s;}
std::optional<bool> boolean(std::string_view s){if(s=="true"||s=="1")return true;if(s=="false"||s=="0")return false;return {};}
int home(){if(!getuid()||getuid()!=geteuid()||getgid()!=getegid())return -1;const auto* pw=getpwuid(getuid());if(!pw||!pw->pw_dir||pw->pw_dir[0]!='/')return -1;std::string path=pw->pw_dir;Fd fd(open("/",O_RDONLY|O_DIRECTORY|O_CLOEXEC));if(fd.n<0)return -1;for(std::size_t start=1;start<path.size();){auto end=path.find('/',start);auto part=path.substr(start,end==path.npos?path.npos:end-start);if(part.empty()||part=="."||part=="..")return -1;int next=openat(fd.n,part.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);if(next<0)return -1;close(fd.n);fd.n=next;if(end==path.npos)break;start=end+1;}struct stat st{};if(fstat(fd.n,&st)||st.st_uid!=getuid()||(st.st_mode&0022))return -1;int result=fd.n;fd.n=-1;return result;}
bool ownedDirectory(int fd){struct stat s{};return fd>=0&&!fstat(fd,&s)&&S_ISDIR(s.st_mode)&&s.st_uid==getuid()&&!(s.st_mode&0022);}
}
std::optional<LegacyPreferences> parseLegacyPreferences(std::string_view bytes){
    if(bytes.size()>limit||bytes.find('\0')!=bytes.npos)return {};
    LegacyPreferences out;std::string section;bool artwork=false,automatic=false,channel=false;
    while(!bytes.empty()){
        const auto end=bytes.find('\n');auto line=trim(bytes.substr(0,end));if(end==bytes.npos)bytes={};else bytes.remove_prefix(end+1);
        if(line.empty()||line.front()==';'||line.front()=='#')continue;
        if(line.front()=='['){if(line.size()<3||line.back()!=']')return {};section=std::string(line.substr(1,line.size()-2));continue;}
        auto eq=line.find('=');if(eq==line.npos)continue;auto key=trim(line.substr(0,eq)),val=trim(line.substr(eq+1));
        if(section=="appearance"&&key=="artwork"){if(artwork)return {};artwork=true;out.artwork=boolean(val);if(!out.artwork)return {};}
        if(section=="updates"&&key=="automaticSignedCheck"){if(automatic)return {};automatic=true;out.automaticSignedCheck=boolean(val);if(!out.automaticSignedCheck)return {};}
        if(section=="updates"&&key=="channel"){if(channel)return {};channel=true;if(val!="alpha"&&val!="beta"&&val!="stable")return {};out.channel=std::string(val);}
    }
    return out;
}
std::optional<LegacyPreferences> readLegacyPreferences(){
    Fd h(home());if(h.n<0)return {};Fd config(openat(h.n,".config",O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));if(!ownedDirectory(config.n))return {};
    Fd app(openat(config.n,"SysPulse",O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));if(!ownedDirectory(app.n))return {};
    Fd file(openat(app.n,"SysPulse.ini",O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC));struct stat a{},b{};
    if(file.n<0||fstat(file.n,&a)||!S_ISREG(a.st_mode)||a.st_uid!=getuid()||a.st_nlink!=1||(a.st_mode&0022)||a.st_size<0||static_cast<std::size_t>(a.st_size)>limit)return {};
    std::string bytes;std::array<char,4096> block{};
    for(;;){auto n=read(file.n,block.data(),block.size());if(n<0&&errno==EINTR)continue;if(n<0||static_cast<std::size_t>(n)>limit-bytes.size())return {};if(!n)break;bytes.append(block.data(),static_cast<std::size_t>(n));}
    if(fstat(file.n,&b)||a.st_size!=b.st_size||bytes.size()!=static_cast<std::size_t>(a.st_size)||a.st_mtim.tv_sec!=b.st_mtim.tv_sec||a.st_mtim.tv_nsec!=b.st_mtim.tv_nsec||a.st_ctim.tv_sec!=b.st_ctim.tv_sec||a.st_ctim.tv_nsec!=b.st_ctim.tv_nsec)return {};
    return parseLegacyPreferences(bytes);
}
bool importLegacyArtwork(bool reviewed){const auto legacy=readLegacyPreferences();if(!legacy||!legacy->artwork||*legacy->artwork!=reviewed)return false;auto current=loadAppearance();current.artwork=reviewed;return saveAppearance(current);}
}
