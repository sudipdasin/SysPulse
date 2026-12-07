// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/device_rates.hpp"
#include <algorithm>
#include <charconv>
#include <cerrno>
#include <cmath>
#include <string_view>
#if defined(__linux__)
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <memory>
#endif
namespace syspulse::native {
namespace {
using Key=std::pair<DeviceKind,std::string_view>;
constexpr std::size_t cap=256;
bool validName(const std::string& name){return !name.empty()&&name.size()<=128&&name!="."&&name!=".."&&std::none_of(name.begin(),name.end(),[](unsigned char c){return c<=32||c==127||c=='/';});}
#if defined(__linux__)
// Sysfs class directories deliberately use symlinks; the final attribute must
// be a regular inode. Pin it before opening data, including for test fixtures.
struct AttributeFd {int n;~AttributeFd(){if(n>=0)close(n);} AttributeFd(const AttributeFd&)=delete;AttributeFd& operator=(const AttributeFd&)=delete;explicit AttributeFd(int value):n(value){}};
std::optional<std::string> readSmall(const std::string& path){
    AttributeFd pin(open(path.c_str(),O_PATH|O_NOFOLLOW|O_CLOEXEC));struct stat a{},b{},c{};
    if(pin.n<0||fstat(pin.n,&a)||!S_ISREG(a.st_mode))return {};
    AttributeFd fd(open(("/proc/self/fd/"+std::to_string(pin.n)).c_str(),O_RDONLY|O_CLOEXEC|O_NONBLOCK));
    if(fd.n<0||fstat(fd.n,&b)||!S_ISREG(b.st_mode)||a.st_dev!=b.st_dev||a.st_ino!=b.st_ino)return {};
    std::array<char,1024> bytes{};std::size_t used=0;
    while(used<bytes.size()){
        const auto n=read(fd.n,bytes.data()+used,bytes.size()-used);
        if(n<0&&errno==EINTR)continue;
        if(n<0)return {};
        if(n==0)break;
        used+=static_cast<std::size_t>(n);
    }
    if(used==bytes.size())return {};
    AttributeFd current(open(path.c_str(),O_PATH|O_NOFOLLOW|O_CLOEXEC));
    if(current.n<0||fstat(current.n,&c)||!S_ISREG(c.st_mode)||a.st_dev!=c.st_dev||a.st_ino!=c.st_ino)return {};
    // Attribute bytes are live counters, so metadata/size are not content proofs.
    return std::string(bytes.data(),used);
}
constexpr std::string_view whitespace=" \t\n\r\v\f";
std::optional<std::uint64_t> nextNumber(std::string_view& value){auto start=value.find_first_not_of(whitespace);if(start==value.npos)return {};value.remove_prefix(start);auto end=value.find_first_of(whitespace);auto token=value.substr(0,end);std::uint64_t n{};auto r=std::from_chars(token.data(),token.data()+token.size(),n);if(r.ec!=std::errc{}||r.ptr!=token.data()+token.size())return {};value.remove_prefix(token.size());return n;}
std::optional<std::uint64_t> number(std::string_view value){auto n=nextNumber(value);return n&&value.find_first_not_of(whitespace)==value.npos?n:std::nullopt;}
std::optional<std::uint64_t> readNumber(const std::string& path){auto raw=readSmall(path);return raw?number(*raw):std::nullopt;}
std::optional<DeviceCounter> disk(const std::string& name,const std::string& root){const auto dir=root+name+"/";auto first=readNumber(dir+"diskseq");if(!first||!*first)return {};auto stats=readSmall(dir+"stat");auto last=readNumber(dir+"diskseq");if(!stats||first!=last)return {};std::string_view stream(*stats);std::array<std::uint64_t,11> fields{};for(auto& f:fields){auto v=nextNumber(stream);if(!v)return {};f=*v;} // Kernel versions may append numeric discard/flush counters.
    while(stream.find_first_not_of(whitespace)!=stream.npos){if(!nextNumber(stream))return {};}return DeviceCounter{DeviceKind::Disk,name,std::to_string(*first),fields[2],fields[6]};}
std::optional<std::string> netId(const std::string& dir){auto a=readNumber(dir+"ifindex"),b=readNumber(dir+"iflink");if(!a||!b||!*a||!*b)return {};return std::to_string(*a)+":"+std::to_string(*b);}
std::optional<DeviceCounter> network(const std::string& name,const std::string& root){const auto dir=root+name+"/";auto first=netId(dir);if(!first)return {};auto rx=readNumber(dir+"statistics/rx_bytes"),tx=readNumber(dir+"statistics/tx_bytes");auto last=netId(dir);if(!rx||!tx||first!=last)return {};return DeviceCounter{DeviceKind::Network,name,*first,*rx,*tx};}
void collect(DeviceSample& sample,const char* root,std::optional<DeviceCounter>(*reader)(const std::string&,const std::string&)){auto close=[](DIR* d){closedir(d);};std::unique_ptr<DIR,decltype(close)> dir(opendir(root),close);if(!dir){sample.truncated=true;return;}std::size_t examined=0;for(;;){errno=0;auto* e=readdir(dir.get());if(!e){if(errno)sample.truncated=true;break;}std::string name(e->d_name);if(!validName(name))continue;if(++examined>cap||sample.counters.size()>=cap){sample.truncated=true;break;}if(auto row=reader(name,root))sample.counters.push_back(std::move(*row));else sample.truncated=true;}}
#endif
}
DeviceSample detail::captureDevicesAt(const std::string& blockRoot,const std::string& networkRoot){DeviceSample s;s.time=Sample::Clock::now();
#if defined(__linux__)
    const auto rooted=[](const std::string& path){return !path.empty()&&path.back()!='/'?path+"/":path;};
    const auto block=rooted(blockRoot),networkPath=rooted(networkRoot);
    DeviceSample disks,net;collect(disks,block.c_str(),disk);collect(net,networkPath.c_str(),network);
    // Preserve both classes under pressure. Use the other class's unused capacity.
    const auto dn=std::min(disks.counters.size(),cap-std::min(net.counters.size(),cap/2));
    const auto nn=std::min(net.counters.size(),cap-dn);
    s.truncated=disks.truncated||net.truncated||dn<disks.counters.size()||nn<net.counters.size();
    s.counters.reserve(dn+nn);for(size_t i=0;i<dn;++i)s.counters.push_back(std::move(disks.counters[i]));for(size_t i=0;i<nn;++i)s.counters.push_back(std::move(net.counters[i]));
#else
    (void)blockRoot;(void)networkRoot;
#endif
    return s;
}
DeviceSample captureDevices(){return detail::captureDevicesAt("/sys/class/block/","/sys/class/net/");}
std::optional<std::vector<DeviceRate>> deviceRates(const DeviceSample& before,const DeviceSample& after){const double seconds=std::chrono::duration<double>(after.time-before.time).count();if(!(seconds>0)||!std::isfinite(seconds)||seconds>30||before.counters.size()>cap||after.counters.size()>cap)return {};std::vector<std::pair<Key,const DeviceCounter*>> old;std::vector<Key> seen;old.reserve(before.counters.size());seen.reserve(after.counters.size());auto key=[](const DeviceCounter& row){return Key{row.kind,row.name};};auto valid=[](const DeviceCounter& row){return (row.kind==DeviceKind::Disk||row.kind==DeviceKind::Network)&&validName(row.name);};for(const auto& row:before.counters){if(!valid(row))return {};old.emplace_back(key(row),&row);}for(const auto& row:after.counters){if(!valid(row))return {};seen.push_back(key(row));}std::sort(old.begin(),old.end(),[](const auto& a,const auto& b){return a.first<b.first;});std::sort(seen.begin(),seen.end());if(std::adjacent_find(old.begin(),old.end(),[](const auto& a,const auto& b){return a.first==b.first;})!=old.end()||std::adjacent_find(seen.begin(),seen.end())!=seen.end())return {};std::vector<DeviceRate> result;result.reserve(after.counters.size());for(const auto& row:after.counters){const auto k=key(row);const auto it=std::lower_bound(old.begin(),old.end(),k,[](const auto& a,const Key& b){return a.first<b;});if(it==old.end()||it->first!=k||row.identity.empty()||it->second->identity!=row.identity)continue;auto rx=counterRate(it->second->read,row.read,seconds),tx=counterRate(it->second->write,row.write,seconds);if(!rx||!tx)continue;const double scale=row.kind==DeviceKind::Disk?512:1;result.push_back({row.kind,row.name,*rx*scale,*tx*scale});}return result;}
}
