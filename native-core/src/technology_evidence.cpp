// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/technology_evidence.hpp"
#include "evidence_file.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <tuple>
#if defined(__linux__)
#include <openssl/evp.h>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cerrno>
#include <chrono>
#endif
namespace syspulse::native {
namespace {
TechnologyOperationResult fail(const char* text){return {2,std::string(text)+"\n"};}
#if defined(__linux__)
constexpr std::uint64_t fileCap=64ULL*1024*1024, totalCap=256ULL*1024*1024, imageCap=8ULL*1024*1024*1024;
constexpr std::size_t entryCap=4096, outputCap=12000;
using Clock=std::chrono::steady_clock;
using namespace evidence_file;
std::string hex(const unsigned char* bytes,std::size_t n){static const char table[]="0123456789abcdef";std::string s;for(std::size_t i=0;i<n;++i){s+=table[bytes[i]>>4];s+=table[bytes[i]&15];}return s;}
std::string nameText(std::string_view s){std::string out;for(unsigned char c:s){if(c>=32&&c<127&&c!='\\')out+=static_cast<char>(c);else out+="\\x"+hex(&c,1);}return out;}
std::optional<std::string> digest(int fd,const struct stat& original,Clock::time_point deadline,std::uint64_t cap=fileCap){struct stat before{},after{};if(fstat(fd,&before)||!regular(before)||!same(before,original)||static_cast<std::uint64_t>(before.st_size)>cap)return {};std::unique_ptr<EVP_MD_CTX,decltype(&EVP_MD_CTX_free)> ctx(EVP_MD_CTX_new(),EVP_MD_CTX_free);if(!ctx||EVP_DigestInit_ex(ctx.get(),EVP_sha256(),nullptr)!=1)return {};std::array<unsigned char,65536> buf{};std::uint64_t count=0;for(;;){if(Clock::now()>deadline)return {};auto n=read(fd,buf.data(),buf.size());if(n<0&&errno==EINTR)continue;if(n<0)return {};if(!n)break;count+=static_cast<std::uint64_t>(n);if(count>static_cast<std::uint64_t>(before.st_size)||EVP_DigestUpdate(ctx.get(),buf.data(),static_cast<std::size_t>(n))!=1)return {}; }if(fstat(fd,&after)||!same(before,after)||count!=static_cast<std::uint64_t>(before.st_size))return {};unsigned char hash[EVP_MAX_MD_SIZE];unsigned size=0;if(EVP_DigestFinal_ex(ctx.get(),hash,&size)!=1||size!=32)return {};return hex(hash,size);}
TechnologyOperationResult fingerprint(const std::string& path){auto fd=openPath(path,false);struct stat st{};if(fd.n<0||fstat(fd.n,&st)||!regular(st))return fail("Select a regular file without symlinks or special paths.");auto input=readable(fd.n,st);auto h=input.n<0?std::optional<std::string>{}:digest(input.n,st,Clock::now()+std::chrono::seconds(60),imageCap);auto current=openPath(path,false);struct stat now{};if(current.n<0||fstat(current.n,&now)||!same(st,now)||!mountIdentity(fd.n)||mountIdentity(fd.n)!=mountIdentity(current.n))h.reset();if(!h)return {4,"File exceeded 8 GiB, changed, exceeded time budget or could not be read; no digest certified.\n"};return {0,"SHA256: "+*h+"\nBytes: "+std::to_string(st.st_size)+"\nLocal file fingerprint only; not a recovery certification.\n"};}
struct Entry {std::string name;struct stat st{};};
TechnologyOperationResult duplicates(const std::string& path){auto fd=openPath(path,true);struct stat initial{},final{};if(fd.n<0||fstat(fd.n,&initial)||!evidenceFilesystem(fd.n))return fail("Select an explicit directory without symlinks or special paths.");const auto mount=mountIdentity(fd.n);if(!mount)return {4,"Directory mount identity unavailable; no duplicate evidence issued.\n"};int copy=fcntl(fd.n,F_DUPFD_CLOEXEC,3);if(copy<0)return {4,"Directory descriptor unavailable.\n"};DIR* raw=fdopendir(copy);if(!raw){close(copy);return {4,"Directory enumeration unavailable.\n"};}struct DirClose {void operator()(DIR* p)const{closedir(p);}};std::unique_ptr<DIR,DirClose> stream(raw);std::vector<Entry> files;std::set<std::pair<dev_t,ino_t>> seen;std::size_t skipped=0,aliases=0,entries=0;bool incomplete=false;auto deadline=Clock::now()+std::chrono::seconds(12);for(;;){if(Clock::now()>deadline){incomplete=true;break;}errno=0;auto* e=readdir(stream.get());if(!e){if(errno)incomplete=true;break;}std::string name=e->d_name;if(name=="."||name=="..")continue;if(++entries>entryCap){incomplete=true;break;}struct stat st{};if(fstatat(fd.n,name.c_str(),&st,AT_SYMLINK_NOFOLLOW)){++skipped;incomplete=true;continue;}if(!regular(st)){++skipped;continue;}Fd pinned(openat(fd.n,name.c_str(),O_PATH|O_NOFOLLOW|O_CLOEXEC));struct stat checked{};if(pinned.n<0||fstat(pinned.n,&checked)||!same(st,checked)||mountIdentity(pinned.n)!=mount||!evidenceFilesystem(pinned.n)){incomplete=true;break;}files.push_back({std::move(name),st});}
if(incomplete)return {4,"Directory enumeration incomplete; no duplicate evidence issued.\n"};
std::sort(files.begin(),files.end(),[](const Entry& a,const Entry& b){return a.name<b.name;});std::map<off_t,std::vector<const Entry*>> sizes;for(const auto& e:files){if(!seen.emplace(e.st.st_dev,e.st.st_ino).second){++aliases;continue;}sizes[e.st.st_size].push_back(&e);}std::map<std::pair<off_t,std::string>,std::vector<const Entry*>> groups;std::uint64_t readBytes=0;std::size_t hashed=0;for(const auto& [size,candidates]:sizes){if(candidates.size()<2)continue;for(const auto* e:candidates){auto bytes=static_cast<std::uint64_t>(size);if(bytes>fileCap||bytes>totalCap-readBytes||Clock::now()>deadline){incomplete=true;continue;}readBytes+=bytes;Fd pinned(openat(fd.n,e->name.c_str(),O_PATH|O_CLOEXEC|O_NOFOLLOW));auto f=mountIdentity(pinned.n)==mount?readable(pinned.n,e->st):Fd();auto h=f.n<0?std::optional<std::string>{}:digest(f.n,e->st,deadline);if(!h){incomplete=true;continue;}++hashed;groups[{size,*h}].push_back(e);}}
// Revalidate every observed regular file, including singleton sizes, before issuing evidence.
for(const auto& e:files){struct stat now{};Fd pinned(openat(fd.n,e.name.c_str(),O_PATH|O_NOFOLLOW|O_CLOEXEC));if(pinned.n<0||fstat(pinned.n,&now)||!same(e.st,now)||mountIdentity(pinned.n)!=mount){incomplete=true;break;}}auto current=openPath(path,true);if(fstat(fd.n,&final)||!same(initial,final)||current.n<0||fstat(current.n,&final)||!same(initial,final)||mountIdentity(current.n)!=mount)incomplete=true;if(incomplete)return {4,"Scan incomplete or directory changed; no duplicate evidence issued.\n"};
std::string out="Independent native SHA256 duplicate preview (nonrecursive; no deletion)\nRegular unique inodes: "+std::to_string(seen.size())+"\nHardlink aliases excluded: "+std::to_string(aliases)+"\nNonregular entries skipped: "+std::to_string(skipped)+"\nFiles hashed: "+std::to_string(hashed)+"\nBytes read: "+std::to_string(readBytes)+"\n";std::size_t matches=0;for(const auto& [key,group]:groups){if(group.size()<2)continue;++matches;out+="\nGroup: "+std::to_string(key.first)+" bytes, SHA256 "+key.second+"\n";for(auto* e:group){out+="  "+nameText(e->name)+"\n";if(out.size()>outputCap)return {4,"Duplicate report exceeded display cap; narrow the directory.\n"};}}out+="\nDuplicate groups: "+std::to_string(matches)+"\nReview only; no reclaimable-space estimate or authorization to delete.\n";return {0,std::move(out)};}
#endif
}
TechnologyOperationResult technologyEvidence(const std::vector<std::string>& a){
#if defined(__linux__)
if(!getuid()||getuid()!=geteuid()||getgid()!=getegid())return fail("Ordinary account required.");
if(a.size()==3&&a[0]=="verify-fingerprint"){
    const auto& expected=a[2];if(expected.size()!=64||!std::all_of(expected.begin(),expected.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');}))return fail("Expected exactly 64 lowercase hexadecimal SHA256 characters.");
    auto result=fingerprint(a[1]);if(result.status)return result;
    if(result.report.compare(0,72,"SHA256: "+expected)!=0)return {4,"SHA256 mismatch; image does not match the supplied digest.\n"};
    return {0,"SHA256 matches the supplied digest.\n"+result.report};
}
if(a.size()!=2)return fail("Evidence operation requires one explicit local path.");
if(a[0]=="image-fingerprint")return fingerprint(a[1]);
if(a[0]=="duplicate-verify")return duplicates(a[1]);
return fail("Unknown evidence operation.");
#else
(void)a;return fail("Linux required.");
#endif
}
}
