// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "evidence_file.hpp"
#include <array>
#include <cerrno>
#include <fcntl.h>
#include <optional>
#include <string>
#include <string_view>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <linux/fs.h>
namespace syspulse::native::private_preferences {
struct Fd {int n;explicit Fd(int f):n(f){} ~Fd(){if(n>=0)close(n);} Fd(const Fd&)=delete;};
inline bool same(const struct stat& a,const struct stat& b){return a.st_dev==b.st_dev&&a.st_ino==b.st_ino&&a.st_mode==b.st_mode&&a.st_uid==b.st_uid&&a.st_gid==b.st_gid&&a.st_nlink==b.st_nlink&&a.st_size==b.st_size&&a.st_mtim.tv_sec==b.st_mtim.tv_sec&&a.st_mtim.tv_nsec==b.st_mtim.tv_nsec&&a.st_ctim.tv_sec==b.st_ctim.tv_sec&&a.st_ctim.tv_nsec==b.st_ctim.tv_nsec;}
inline bool valid(const struct stat& s){return S_ISREG(s.st_mode)&&s.st_uid==getuid()&&s.st_nlink==1&&(s.st_mode&07777)==0600;}
struct Record{std::string bytes;struct stat info;};
inline bool named(int dir,const char* name,const struct stat& expected){struct stat s{};return !fstatat(dir,name,&s,AT_SYMLINK_NOFOLLOW)&&same(s,expected);}
inline std::optional<Record> readRecord(int dir,const char* name,std::size_t min,std::size_t max){
    if(max>64||min>max)return {};
    Fd pin(openat(dir,name,O_PATH|O_NOFOLLOW|O_CLOEXEC));struct stat a{},b{};
    if(pin.n<0||fstat(pin.n,&a)||!valid(a)||a.st_size<0||static_cast<std::size_t>(a.st_size)<min||static_cast<std::size_t>(a.st_size)>max)return {};
    auto fd=evidence_file::readable(pin.n,a);if(fd.n<0)return {};
    std::array<char,65> bytes{};std::size_t used=0;
    while(used<max+1){auto n=read(fd.n,bytes.data()+used,max+1-used);if(n<0&&errno==EINTR)continue;if(n<0)return {};if(!n)break;used+=static_cast<std::size_t>(n);}
    if(used!=static_cast<std::size_t>(a.st_size)||fstat(fd.n,&b)||!same(a,b)||!named(dir,name,b))return {};
    return Record{std::string(bytes.data(),used),b};
}
inline std::string tempName(){std::array<unsigned char,16> bytes{};ssize_t n;do{n=getrandom(bytes.data(),bytes.size(),GRND_NONBLOCK);}while(n<0&&errno==EINTR);if(n!=static_cast<ssize_t>(bytes.size()))return {};std::string out=".syspulse-pref-";constexpr char hex[]="0123456789abcdef";for(auto b:bytes){out+=hex[b>>4];out+=hex[b&15];}return out;}
// Callers hold the shared preference lock. No claim of defense against an
// unrestricted same-UID process replacing names between final check and rename.
inline bool exactBytes(int fd,std::string_view data){
    std::array<char,64> bytes{};if(data.size()>bytes.size())return false;
    struct stat a{},b{};if(fstat(fd,&a)||!valid(a)||a.st_size!=static_cast<off_t>(data.size()))return false;
    std::size_t off=0;while(off<data.size()){auto n=pread(fd,bytes.data()+off,data.size()-off,static_cast<off_t>(off));if(n<0&&errno==EINTR)continue;if(n<=0)return false;off+=static_cast<std::size_t>(n);}
    return !fstat(fd,&b)&&same(a,b)&&std::string_view(bytes.data(),off)==data;
}
inline bool publish(int dir,const char* name,std::string_view data,const struct stat* previous){
    if(data.size()>64)return false;
    auto temp=tempName();if(temp.empty())return false;
    Fd fd(openat(dir,temp.c_str(),O_RDWR|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600));if(fd.n<0)return false;
    auto cleanup=[&]{struct stat a{},b{};if(!fstat(fd.n,&a)&&!fstatat(dir,temp.c_str(),&b,AT_SYMLINK_NOFOLLOW)&&a.st_dev==b.st_dev&&a.st_ino==b.st_ino)unlinkat(dir,temp.c_str(),0);};
    std::size_t off=0;while(off<data.size()){auto n=write(fd.n,data.data()+off,data.size()-off);if(n<0&&errno==EINTR)continue;if(n<=0)break;off+=static_cast<std::size_t>(n);}
    struct stat st{};if(off!=data.size()||fchmod(fd.n,0600)||fsync(fd.n)||!exactBytes(fd.n,data)||fstat(fd.n,&st)||!valid(st)||!named(dir,temp.c_str(),st)){cleanup();return false;}
    bool ok=false;
    if(previous){if(named(dir,name,*previous))ok=renameat(dir,temp.c_str(),dir,name)==0;}
    else {
#ifdef SYS_renameat2
        ok=syscall(SYS_renameat2,dir,temp.c_str(),dir,name,RENAME_NOREPLACE)==0;
#endif
    }
    if(!ok){cleanup();return false;}
    return fsync(dir)==0&&exactBytes(fd.n,data)&&!fstat(fd.n,&st)&&valid(st)&&named(dir,name,st);
}
}
