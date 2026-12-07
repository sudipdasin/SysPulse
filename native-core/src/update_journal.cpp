// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/update_journal.hpp"
#include "evidence_file.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <cerrno>
#include <fcntl.h>
#include <sstream>
#include <sys/stat.h>
#include <sys/random.h>
#include <sys/syscall.h>
#include <linux/fs.h>
#include <unistd.h>
namespace syspulse::native {
namespace {
using Path=std::filesystem::path;
bool hex(const std::string& s){return s.size()==64&&std::all_of(s.begin(),s.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');});}
std::optional<std::array<unsigned,5>> version(std::string_view s){std::array<unsigned,5> out{};const std::array<std::string_view,4> sep={".",".","~native.r","+preview"};for(size_t i=0;i<5;++i){size_t n=0;while(n<s.size()&&s[n]>='0'&&s[n]<='9')++n;if(!n||n>6||(n>1&&s[0]=='0'))return {};auto p=std::from_chars(s.data(),s.data()+n,out[i]);if(p.ec!=std::errc{})return {};s.remove_prefix(n);if(i<4){if(s.substr(0,sep[i].size())!=sep[i])return {};s.remove_prefix(sep[i].size());}}if(!s.empty()||!out[3]||!out[4])return {};return out;}
bool valid(const UpdateJournal& r){auto a=version(r.previous),b=version(r.candidate);return a&&b&&*a<*b&&hex(r.token)&&hex(r.releaseDigest)&&hex(r.candidateDigest)&&r.issued>0&&r.accepted>0&&r.accepted<=4102444800LL&&r.issued<=r.accepted+300&&r.archive.size()==31&&r.archive.rfind("syspulse-native-recovery-",0)==0&&std::all_of(r.archive.begin()+25,r.archive.end(),[](char c){return (c>='0'&&c<='9')||(c>='A'&&c<='Z')||(c>='a'&&c<='z');})&&(r.phase=="installing"||r.phase=="installed"||r.phase=="recovering"||r.phase=="recovered");}
int dirfd(const Path& p,uid_t uid){int fd=open(p.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);struct stat st{};if(fd>=0&&(fstat(fd,&st)||st.st_uid!=uid||(st.st_mode&07777)!=0700)){close(fd);return -1;}return fd;}
// The descriptor anchors I/O, but a detached directory must not be reported as
// the current journal. Check identity and private permissions at each boundary.
bool directoryNamed(const Path& p,int fd,uid_t uid){struct stat a{},b{};return !fstat(fd,&a)&&!lstat(p.c_str(),&b)&&S_ISDIR(a.st_mode)&&S_ISDIR(b.st_mode)&&a.st_uid==uid&&b.st_uid==uid&&(a.st_mode&07777)==0700&&(b.st_mode&07777)==0700&&a.st_dev==b.st_dev&&a.st_ino==b.st_ino;}
std::string encode(const UpdateJournal& r){return "SPJ1\n"+r.phase+"\n"+r.previous+"\n"+r.candidate+"\n"+r.token+"\n"+r.releaseDigest+"\n"+r.candidateDigest+"\n"+r.archive+"\n"+std::to_string(r.issued)+"\n"+std::to_string(r.accepted)+"\n";}
std::optional<UpdateJournal> decode(const std::string& data){std::istringstream in(data);std::string magic,extra;UpdateJournal r;if(!(in>>magic>>r.phase>>r.previous>>r.candidate>>r.token>>r.releaseDigest>>r.candidateDigest>>r.archive>>r.issued>>r.accepted)||(in>>extra)||magic!="SPJ1"||!valid(r)||encode(r)!=data)return {};return r;}
}
bool ensureJournalDirectory(const Path& p,uid_t uid){if(mkdir(p.c_str(),0700)&&errno!=EEXIST)return false;int fd=dirfd(p,uid);if(fd<0)return false;int parent=open(p.parent_path().c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);bool ok=parent>=0&&directoryNamed(p,fd,uid)&&fsync(parent)==0&&directoryNamed(p,fd,uid);if(parent>=0)close(parent);close(fd);return ok;}
namespace {
bool sameStat(const struct stat& a,const struct stat& b){return a.st_dev==b.st_dev&&a.st_ino==b.st_ino&&a.st_mode==b.st_mode&&a.st_uid==b.st_uid&&a.st_gid==b.st_gid&&a.st_nlink==b.st_nlink&&a.st_size==b.st_size&&a.st_mtim.tv_sec==b.st_mtim.tv_sec&&a.st_mtim.tv_nsec==b.st_mtim.tv_nsec&&a.st_ctim.tv_sec==b.st_ctim.tv_sec&&a.st_ctim.tv_nsec==b.st_ctim.tv_nsec;}
bool named(int d,const char* leaf,const struct stat& expected){struct stat now{};return !fstatat(d,leaf,&now,AT_SYMLINK_NOFOLLOW)&&sameStat(now,expected);}
JournalRead readAt(int d,uid_t uid,struct stat* identity=nullptr){
    evidence_file::Fd pinned(openat(d,"current",O_PATH|O_NOFOLLOW|O_CLOEXEC));const int e=errno;
    if(pinned.n<0)return {e==ENOENT?JournalStatus::Missing:JournalStatus::Unsafe,{}};
    struct stat candidate{};
    if(fstat(pinned.n,&candidate)||!S_ISREG(candidate.st_mode)||candidate.st_uid!=uid||(candidate.st_mode&07777)!=0600||candidate.st_nlink!=1||candidate.st_size<=0||candidate.st_size>=2048)return {JournalStatus::Unsafe,{}};
    auto reader=evidence_file::readable(pinned.n,candidate);int f=reader.n;
    if(f<0)return {JournalStatus::Unsafe,{}};
    struct stat before{},after{};std::array<char,2048> b{};size_t used=0;
    bool ok=!fstat(f,&before)&&sameStat(candidate,before)&&S_ISREG(before.st_mode)&&before.st_uid==uid&&(before.st_mode&07777)==0600&&before.st_nlink==1&&before.st_size>0&&before.st_size<static_cast<off_t>(b.size());
    while(ok&&used<b.size()){auto n=read(f,b.data()+used,b.size()-used);if(n<0&&errno==EINTR)continue;if(n<0){ok=false;break;}if(!n)break;used+=static_cast<size_t>(n);}
    ok=ok&&!fstat(f,&after)&&before.st_size==static_cast<off_t>(used)&&sameStat(before,after)&&named(d,"current",after);
    if(!ok)return {JournalStatus::Unsafe,{}};
    auto r=decode(std::string(b.data(),used));if(!r)return {JournalStatus::Unsafe,{}};if(identity)*identity=after;return {JournalStatus::Valid,*r};
}
// Read back the exact bounded encoded record from the open inode. Metadata
// alone does not bind the bytes written during an interrupted transaction.
bool exactRecord(int f,const std::string& data,struct stat& identity){
    struct stat before{},after{};std::array<char,2048> buf{};size_t used=0;
    if(data.empty()||data.size()>=buf.size()||fstat(f,&before)||!S_ISREG(before.st_mode)||before.st_size!=static_cast<off_t>(data.size()))return false;
    while(used<data.size()){auto n=pread(f,buf.data()+used,data.size()-used,static_cast<off_t>(used));if(n<0&&errno==EINTR)continue;if(n<=0)return false;used+=static_cast<size_t>(n);}
    if(fstat(f,&after)||!sameStat(before,after)||!std::equal(data.begin(),data.end(),buf.begin()))return false;
    identity=after;return true;
}
std::string randomLeaf(){std::array<unsigned char,16> bytes{};ssize_t n;do{n=getrandom(bytes.data(),bytes.size(),GRND_NONBLOCK);}while(n<0&&errno==EINTR);if(n!=static_cast<ssize_t>(bytes.size()))return {};std::string name=".journal-";constexpr char digits[]="0123456789abcdef";for(auto x:bytes){name+=digits[x>>4];name+=digits[x&15];}return name;}
}
JournalRead readUpdateJournal(const Path& p,uid_t uid){int d=dirfd(p,uid);if(d<0)return {JournalStatus::Unsafe,{}};auto result=readAt(d,uid);if(!directoryNamed(p,d,uid))result={JournalStatus::Unsafe,{}};close(d);return result;}
bool persistUpdateJournal(const Path& p,uid_t uid,const UpdateJournal& r){
    if(!valid(r))return false;
    int d=dirfd(p,uid);if(d<0)return false;
    // Never erase an unsafe recovery record. Callers serialize transactions.
    struct stat old{};const auto previous=readAt(d,uid,&old).status;
    if(previous==JournalStatus::Unsafe||!directoryNamed(p,d,uid)){close(d);return false;}
    const auto leaf=randomLeaf();if(leaf.empty()){close(d);return false;}
    int f=openat(d,leaf.c_str(),O_RDWR|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);if(f<0){close(d);return false;}
    auto data=encode(r);size_t off=0;while(off<data.size()){auto n=write(f,data.data()+off,data.size()-off);if(n<0&&errno==EINTR)continue;if(n<=0)break;off+=static_cast<size_t>(n);}
    struct stat written{};
    bool ok=off==data.size()&&fchmod(f,0600)==0&&fsync(f)==0&&exactRecord(f,data,written)&&S_ISREG(written.st_mode)&&written.st_uid==uid&&(written.st_mode&07777)==0600&&written.st_nlink==1&&written.st_size==static_cast<off_t>(data.size())&&named(d,leaf.c_str(),written)&&directoryNamed(p,d,uid);
    // Callers serialize transactions. A missing record must never overwrite a
    // newly created name. Existing names are checked immediately before rename.
    if(ok){
        ok=named(d,leaf.c_str(),written)&&directoryNamed(p,d,uid);
    }
    if(ok){
        if(previous==JournalStatus::Missing){
#ifdef SYS_renameat2
            ok=syscall(SYS_renameat2,d,leaf.c_str(),d,"current",RENAME_NOREPLACE)==0;
#else
            ok=false;
#endif
        }else ok=named(d,"current",old)&&renameat(d,leaf.c_str(),d,"current")==0;
    }
    if(ok){struct stat published{};ok=fsync(d)==0&&directoryNamed(p,d,uid)&&exactRecord(f,data,published)&&published.st_dev==written.st_dev&&published.st_ino==written.st_ino&&published.st_uid==uid&&(published.st_mode&07777)==0600&&published.st_nlink==1&&named(d,"current",published);}
    // Never unlink a substituted temporary name. Retain the descriptor until done.
    struct stat opened{},candidate{};
    if(!fstat(f,&opened)&&!fstatat(d,leaf.c_str(),&candidate,AT_SYMLINK_NOFOLLOW)&&opened.st_dev==candidate.st_dev&&opened.st_ino==candidate.st_ino)unlinkat(d,leaf.c_str(),0);
    close(f);close(d);return ok;
}
bool journalUncertain(const UpdateJournal& r){return r.phase=="installing"||r.phase=="recovering";}
bool journalVersionAtLeast(const std::string& a,const std::string& b){auto x=version(a),y=version(b);return x&&y&&*x>=*y;}
bool updateJournalAllows(const UpdateJournal& old,const UpdateJournal& next){return valid(old)&&valid(next)&&!journalUncertain(old)&&next.accepted>=old.accepted&&next.previous==(old.phase=="installed"?old.candidate:old.previous)&&next.issued>=old.issued&&(next.issued!=old.issued||next.releaseDigest==old.releaseDigest)&&journalVersionAtLeast(next.candidate,old.candidate)&&next.candidate!=old.candidate;}
}
