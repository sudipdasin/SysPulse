// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#if defined(__linux__)
#include <array>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <fcntl.h>
#include <linux/magic.h>
#include <sys/vfs.h>
#include <optional>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>
namespace syspulse::native::evidence_file {
struct Fd {int n=-1; explicit Fd(int v=-1):n(v){} ~Fd(){if(n>=0)close(n);} Fd(const Fd&)=delete; Fd& operator=(const Fd&)=delete; Fd(Fd&& o)noexcept:n(o.n){o.n=-1;} Fd& operator=(Fd&& o)noexcept{if(this!=&o){if(n>=0)close(n);n=o.n;o.n=-1;}return *this;}};
inline bool cleanPath(std::string_view p){if(p.size()<2||p.size()>4096||p[0]!='/'||p.back()=='/')return false;for(unsigned char c:p)if(c<32||c==127)return false;for(auto root:{"/proc","/sys","/dev","/run"})if(p==root||p.rfind(std::string(root)+"/",0)==0)return false;return true;}
// Walk from a pinned root descriptor. No symlink traversal, including intermediate components.
inline Fd openPath(std::string_view p,bool dir){if(!cleanPath(p))return Fd();Fd fd(open("/",O_RDONLY|O_DIRECTORY|O_CLOEXEC));p.remove_prefix(1);while(fd.n>=0&&!p.empty()){auto i=p.find('/');auto part=p.substr(0,i);if(part.empty()||part=="."||part==".."||part.size()>255)return Fd();const bool last=i==p.npos;std::string name(part);fd=Fd(openat(fd.n,name.c_str(),O_CLOEXEC|O_NOFOLLOW|((!last||dir)?(O_RDONLY|O_DIRECTORY):O_PATH)));if(last)return fd;p.remove_prefix(i+1);}return Fd();}
inline bool same(const struct stat& a,const struct stat& b){return a.st_dev==b.st_dev&&a.st_ino==b.st_ino&&a.st_mode==b.st_mode&&a.st_uid==b.st_uid&&a.st_gid==b.st_gid&&a.st_size==b.st_size&&a.st_nlink==b.st_nlink&&a.st_mtim.tv_sec==b.st_mtim.tv_sec&&a.st_mtim.tv_nsec==b.st_mtim.tv_nsec&&a.st_ctim.tv_sec==b.st_ctim.tv_sec&&a.st_ctim.tv_nsec==b.st_ctim.tv_nsec;}
// Mount identity is checked independently of device/inode: bind mounts can
// have identical st_dev and st_ino. Missing kernel evidence is not a pass.
inline std::optional<std::uint64_t> mountIdentity(int fd){struct statx sx{};if(fd<0||statx(fd,"",AT_EMPTY_PATH|AT_STATX_DONT_SYNC,STATX_MNT_ID,&sx)||!(sx.stx_mask&STATX_MNT_ID))return {};return sx.stx_mnt_id;}
// Refuse kernel-generated pseudo-files even if exposed by an alias outside
// the ordinary /proc, /sys, /dev or /run paths. This is not a filesystem allowlist.
inline bool evidenceFilesystem(int fd){struct statfs st{};if(fd<0||fstatfs(fd,&st))return false;switch(static_cast<unsigned long>(st.f_type)){
case PROC_SUPER_MAGIC:case SYSFS_MAGIC:case DEBUGFS_MAGIC:case TRACEFS_MAGIC:case SECURITYFS_MAGIC:case DEVPTS_SUPER_MAGIC:case CGROUP_SUPER_MAGIC:case CGROUP2_SUPER_MAGIC:case BPF_FS_MAGIC:case NSFS_MAGIC:return false;default:return true;}}
inline bool regular(const struct stat& s){return S_ISREG(s.st_mode)&&s.st_size>=0;}
// Reopen only an already pinned regular inode, never a pathname that may have changed to a device.
inline Fd readable(int pinned,const struct stat& expected){struct stat a{},b{};if(pinned<0||fstat(pinned,&a)||!regular(a)||!same(a,expected)||!evidenceFilesystem(pinned))return Fd();Fd f(open(("/proc/self/fd/"+std::to_string(pinned)).c_str(),O_RDONLY|O_CLOEXEC|O_NONBLOCK));if(f.n<0||fstat(f.n,&b)||!same(a,b)||!evidenceFilesystem(f.n)||mountIdentity(pinned)!=mountIdentity(f.n)||!mountIdentity(f.n))return Fd();return f;}
inline std::optional<std::string> readStable(const std::string& path,std::size_t cap){
    auto pinned=openPath(path,false);struct stat before{},after{},now{};
    if(pinned.n<0||fstat(pinned.n,&before)||!regular(before)||static_cast<std::uint64_t>(before.st_size)>cap)return {};
    auto fd=readable(pinned.n,before);if(fd.n<0)return {};
    std::string bytes;std::array<char,8192> buf{};const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(4);
    for(;;){if(std::chrono::steady_clock::now()>deadline)return {};const auto n=read(fd.n,buf.data(),buf.size());if(n<0&&errno==EINTR)continue;if(n<0)return {};if(!n)break;if(static_cast<std::size_t>(n)>cap-bytes.size())return {};bytes.append(buf.data(),static_cast<std::size_t>(n));}
    auto current=openPath(path,false);if(fstat(fd.n,&after)||current.n<0||fstat(current.n,&now)||!same(before,after)||!same(before,now)||!mountIdentity(pinned.n)||mountIdentity(pinned.n)!=mountIdentity(current.n)||bytes.size()!=static_cast<std::size_t>(before.st_size))return {};return bytes;
}
}
#endif
