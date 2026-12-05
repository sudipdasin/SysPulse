// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/online_cooldown.hpp"
#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <cstdio>
#include <sys/random.h>
#include <string>
#include <sys/file.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
namespace syspulse::native {
namespace {
struct Fd {int value;explicit Fd(int fd):value(fd){} ~Fd(){if(value>=0)close(value);} Fd(const Fd&)=delete; Fd& operator=(const Fd&)=delete;};
constexpr int dirFlags=O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC;
constexpr int fileFlags=O_RDWR|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC;
constexpr std::uint64_t maxDelay=14400000000000ULL;
constexpr std::uint64_t second=1000000000ULL, quotaProbe=900;
constexpr char quotaFile[]="gateway-quota.stamp";
bool gatewayTier(unsigned tier){return tier==4||tier==5;}
struct Stamp {std::uint64_t timestamp,failures,pending;};
static_assert(sizeof(Stamp)==24);
std::uint64_t delay(unsigned tier,std::uint64_t failures){const std::uint64_t base=tier==2?3600000000000ULL:80000000000ULL;return std::min(maxDelay,base<<std::min<std::uint64_t>(failures,8));}
bool ordinary(){return getuid()!=0&&getuid()==geteuid()&&getgid()==getegid();}
bool validDirectory(int fd,uid_t owner,bool privateDir){struct stat st{};return fd>=0&&fstat(fd,&st)==0&&S_ISDIR(st.st_mode)&&st.st_uid==owner&&(privateDir?(st.st_mode&07777)==0700:(st.st_mode&0022)==0);}
bool matchesDirectory(int fd,OnlineAttempt attempt){struct stat st{};return validDirectory(fd,getuid(),true)&&fstat(fd,&st)==0&&static_cast<std::uint64_t>(st.st_dev)==attempt.device&&static_cast<std::uint64_t>(st.st_ino)==attempt.inode;}
bool acquire(int fd){if(!validDirectory(fd,getuid(),true))return false;for(unsigned i=0;i<50;++i){if(flock(fd,LOCK_EX|LOCK_NB)==0)return true;if(errno!=EINTR&&errno!=EWOULDBLOCK&&errno!=EAGAIN)return false;poll(nullptr,0,5);}return false;}
// All writers share the directory lock. Keep the legacy wire sizes so older
// readers remain compatible. Publish complete files, never in-place writes.
bool privateRecord(const struct stat& st){return S_ISREG(st.st_mode)&&st.st_uid==getuid()&&st.st_nlink==1&&(st.st_mode&07777)==0600;}
bool sameRecord(const struct stat& a,const struct stat& b){return privateRecord(a)&&privateRecord(b)&&a.st_dev==b.st_dev&&a.st_ino==b.st_ino&&a.st_size==b.st_size&&a.st_mtim.tv_sec==b.st_mtim.tv_sec&&a.st_mtim.tv_nsec==b.st_mtim.tv_nsec&&a.st_ctim.tv_sec==b.st_ctim.tv_sec&&a.st_ctim.tv_nsec==b.st_ctim.tv_nsec;}
struct Record {bool exists=false;struct stat identity{};};
bool readRecord(int directory,const char* path,void* bytes,std::size_t capacity,std::size_t legacy,Record& record){
 Fd fd(openat(directory,path,fileFlags));if(fd.value<0)return errno==ENOENT;
 struct stat before{},after{},named{};
 if(fstat(fd.value,&before)||!privateRecord(before)||(before.st_size!=static_cast<off_t>(capacity)&&before.st_size!=static_cast<off_t>(legacy)))return false;
 ssize_t n;do{n=pread(fd.value,bytes,static_cast<std::size_t>(before.st_size),0);}while(n<0&&errno==EINTR);
 if(n!=before.st_size||fstat(fd.value,&after)||!sameRecord(before,after)||fstatat(directory,path,&named,AT_SYMLINK_NOFOLLOW)||!sameRecord(after,named))return false;
 record={true,after};return true;
}
bool unchanged(int directory,const char* path,const Record& record){struct stat named{};if(fstatat(directory,path,&named,AT_SYMLINK_NOFOLLOW)!=0)return !record.exists&&errno==ENOENT;return record.exists&&sameRecord(record.identity,named);}
bool readStamp(int directory,const char* path,Stamp& s,Record& record){return readRecord(directory,path,&s,sizeof(s),8,record)&&s.failures<=8&&s.pending<=1&&(!s.pending||s.failures>0);}
bool persist(int directory,const char* path,const void* bytes,std::size_t size,const Record& old){
 if(!validDirectory(directory,getuid(),true)||!unchanged(directory,path,old))return false;
 std::uint64_t nonce=0;ssize_t n;do{n=getrandom(&nonce,sizeof(nonce),GRND_NONBLOCK);}while(n<0&&errno==EINTR);if(n!=sizeof(nonce))return false;
 const std::string temp=".cooldown-"+std::to_string(getpid())+"-"+std::to_string(nonce);
 Fd f(openat(directory,temp.c_str(),fileFlags|O_CREAT|O_EXCL,0600));if(f.value<0)return false;
 struct stat pinned{},named{};
 // Remove only the temporary inode we created, never a substituted name.
 auto cleanup=[&]{struct stat a{},b{};if(!fstat(f.value,&a)&&!fstatat(directory,temp.c_str(),&b,AT_SYMLINK_NOFOLLOW)&&a.st_dev==b.st_dev&&a.st_ino==b.st_ino)unlinkat(directory,temp.c_str(),0);};
 if(fstat(f.value,&pinned)||!privateRecord(pinned)){cleanup();return false;}
 do{n=pwrite(f.value,bytes,size,0);}while(n<0&&errno==EINTR);
 if(n!=static_cast<ssize_t>(size)||fdatasync(f.value)||fstat(f.value,&pinned)||!privateRecord(pinned)||pinned.st_size!=static_cast<off_t>(size)||fstatat(directory,temp.c_str(),&named,AT_SYMLINK_NOFOLLOW)||!sameRecord(pinned,named)||!validDirectory(directory,getuid(),true)||!unchanged(directory,path,old)){cleanup();return false;}
 // The no-replace case is atomic even if another name appeared. Replacement
 // is serialized for cooperating clients; same-UID hostile rename races remain.
 const int rc=old.exists?renameat(directory,temp.c_str(),directory,path):renameat2(directory,temp.c_str(),directory,path,RENAME_NOREPLACE);
 if(rc){cleanup();return false;}
 if(fsync(directory)||fstat(f.value,&pinned)||fstatat(directory,path,&named,AT_SYMLINK_NOFOLLOW)||!sameRecord(pinned,named)||!validDirectory(directory,getuid(),true))return false;
 return true;
}
bool quotaDeadline(int directory,const char* path,std::uint64_t& until,Record& record){return readRecord(directory,path,&until,8,8,record);}
std::string providerQuotaName(unsigned tier){return "provider-quota-"+std::to_string(tier)+".stamp";}
std::string name(unsigned tier){return "tier-"+std::to_string(tier)+".stamp";}
int stateDirectory(){if(!ordinary())return -1;Fd run(open("/run",dirFlags));if(!validDirectory(run.value,0,false))return -1;Fd users(openat(run.value,"user",dirFlags));if(!validDirectory(users.value,0,false))return -1;Fd runtime(openat(users.value,std::to_string(getuid()).c_str(),dirFlags));if(!validDirectory(runtime.value,getuid(),true))return -1;if(mkdirat(runtime.value,"syspulse-online",0700)!=0&&errno!=EEXIST)return -1;int fd=openat(runtime.value,"syspulse-online",dirFlags);if(!validDirectory(fd,getuid(),true)){if(fd>=0)close(fd);return -1;}return fd;}
std::optional<std::uint64_t> nowNs(){struct timespec now{};if(clock_gettime(CLOCK_BOOTTIME,&now)!=0||now.tv_sec<0||now.tv_nsec<0||now.tv_nsec>=1000000000L)return {};auto sec=static_cast<std::uint64_t>(now.tv_sec);if(sec>UINT64_MAX/1000000000ULL-1)return {};return sec*1000000000ULL+static_cast<std::uint64_t>(now.tv_nsec);}
}
std::optional<OnlineAttempt> detail::beginOnlineAttemptAt(int directory,unsigned tier,std::uint64_t now){
 if(!ordinary()||tier>=7||!validDirectory(directory,getuid(),true))return {};
 Fd lock(openat(directory,".",dirFlags));if(!acquire(lock.value))return {};
 if(gatewayTier(tier)){std::uint64_t until=0;Record quota;if(!quotaDeadline(lock.value,quotaFile,until,quota)||now<until)return {};
  until=0;quota={};const auto provider=providerQuotaName(tier);if(!quotaDeadline(lock.value,provider.c_str(),until,quota)||now<until)return {}; }
 const auto path=name(tier);Stamp s{};Record record;
 if(!readStamp(lock.value,path.c_str(),s,record))return {};
 if(record.exists&&(now<s.timestamp||now-s.timestamp<delay(tier,s.failures)))return {};
 // Pessimistically charge failure before I/O; abandoned attempts never reset backoff.
 s={now,std::min<std::uint64_t>(8,s.failures+1),1};if(!persist(lock.value,path.c_str(),&s,sizeof(s),record))return {};
 struct stat identity{};if(fstat(lock.value,&identity))return {};
 return OnlineAttempt{tier,now,static_cast<std::uint64_t>(identity.st_dev),static_cast<std::uint64_t>(identity.st_ino)};
}
bool detail::finishOnlineAttemptAt(int directory,OnlineAttempt attempt,bool success){
 if(!ordinary()||attempt.tier>=7||!validDirectory(directory,getuid(),true))return false;
 Fd lock(openat(directory,".",dirFlags));if(!acquire(lock.value)||!matchesDirectory(lock.value,attempt))return false;
 const auto path=name(attempt.tier);Stamp s{};Record record;if(!readStamp(lock.value,path.c_str(),s,record)||!record.exists||s.timestamp!=attempt.stamp||!s.pending)return false;
 s.pending=0;if(success)s.failures=0;return persist(lock.value,path.c_str(),&s,sizeof(s),record);
}
bool detail::finishGatewayQuotaAt(int directory,OnlineAttempt attempt,std::uint64_t now,std::int64_t utc){
 if(!ordinary()||!gatewayTier(attempt.tier)||!validDirectory(directory,getuid(),true)||now<attempt.stamp||now-attempt.stamp>120*second)return false;
 Fd lock(openat(directory,".",dirFlags));if(!acquire(lock.value)||!matchesDirectory(lock.value,attempt))return false;
 const auto path=name(attempt.tier);Stamp s{};Record record;
 if(!readStamp(lock.value,path.c_str(),s,record)||!record.exists||s.timestamp!=attempt.stamp||!s.pending)return false;
 // Probe at most every 15 min on a subsequent explicitly consented run.
 // Near UTC renewal, retry after the boundary (+5s), never before base spacing.
 // Bounded interval avoids a full-day lockout on a skewed local wall clock.
 const auto wait=utc<0?quotaProbe:std::min(quotaProbe,86400-static_cast<std::uint64_t>(utc)%86400+5);
 if(now>UINT64_MAX-wait*second)return false;
 std::uint64_t until=0;Record quota;if(!quotaDeadline(lock.value,quotaFile,until,quota))return false;until=std::max(until,now+wait*second);if(!persist(lock.value,quotaFile,&until,sizeof(until),quota))return false;
 // A typed quota refusal is not a transport failure. Keep base rate limit;
 // the shared deadline remains in force even if another in-flight call succeeds.
 s.pending=0;s.failures=0;return persist(lock.value,path.c_str(),&s,sizeof(s),record);
}
bool detail::finishProviderQuotaAt(int directory,OnlineAttempt attempt,std::uint64_t now){
 if(!ordinary()||!gatewayTier(attempt.tier)||!validDirectory(directory,getuid(),true)||now<attempt.stamp||now-attempt.stamp>120*second||now>UINT64_MAX-quotaProbe*second)return false;
 Fd lock(openat(directory,".",dirFlags));if(!acquire(lock.value)||!matchesDirectory(lock.value,attempt))return false;
 const auto path=name(attempt.tier);Stamp s{};Record record;
 if(!readStamp(lock.value,path.c_str(),s,record)||!record.exists||s.timestamp!=attempt.stamp||!s.pending)return false;
 // Upstream provider limits need not reset at midnight UTC. Probe only on a
 // subsequent consented run, after a full bounded interval. Never clear a
 // shared gateway deadline or affect another provider's state.
 const auto provider=providerQuotaName(attempt.tier);std::uint64_t until=0;Record quota;
 if(!quotaDeadline(lock.value,provider.c_str(),until,quota))return false;
 until=std::max(until,now+quotaProbe*second);
 if(!persist(lock.value,provider.c_str(),&until,sizeof(until),quota))return false;
 s.pending=0;s.failures=0;return persist(lock.value,path.c_str(),&s,sizeof(s),record);
}
bool finishProviderQuota(OnlineAttempt attempt){Fd state(stateDirectory());auto now=nowNs();return now&&detail::finishProviderQuotaAt(state.value,attempt,*now);}
bool finishGatewayQuota(OnlineAttempt attempt){Fd state(stateDirectory());auto now=nowNs();const auto utc=time(nullptr);return now&&detail::finishGatewayQuotaAt(state.value,attempt,*now,utc);}
bool detail::reserveOnlineCooldownAt(int directory,unsigned tier,std::uint64_t now){auto attempt=beginOnlineAttemptAt(directory,tier,now);return attempt&&finishOnlineAttemptAt(directory,*attempt,true);}
std::optional<OnlineAttempt> beginOnlineAttempt(unsigned tier){if(tier>=7)return {};Fd state(stateDirectory());auto now=nowNs();if(!now)return {};auto attempt=detail::beginOnlineAttemptAt(state.value,tier,*now);if(!attempt)return {};Fd current(stateDirectory());return matchesDirectory(current.value,*attempt)?attempt:std::nullopt;}
bool finishOnlineAttempt(OnlineAttempt attempt,bool success){Fd state(stateDirectory());return detail::finishOnlineAttemptAt(state.value,attempt,success);}
bool reserveOnlineCooldown(unsigned tier){auto attempt=beginOnlineAttempt(tier);return attempt&&finishOnlineAttempt(*attempt,true);}
}
