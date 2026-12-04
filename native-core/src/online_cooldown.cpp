// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/online_cooldown.hpp"
#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <poll.h>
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
struct Stamp {std::uint64_t timestamp,failures,pending;};
static_assert(sizeof(Stamp)==24);
std::uint64_t delay(unsigned tier,std::uint64_t failures){const std::uint64_t base=tier==2?3600000000000ULL:80000000000ULL;return std::min(maxDelay,base<<std::min<std::uint64_t>(failures,8));}
bool ordinary(){return getuid()!=0&&getuid()==geteuid()&&getgid()==getegid();}
bool validDirectory(int fd,uid_t owner,bool privateDir){struct stat st{};return fd>=0&&fstat(fd,&st)==0&&S_ISDIR(st.st_mode)&&st.st_uid==owner&&(privateDir?(st.st_mode&07777)==0700:(st.st_mode&0022)==0);}
bool acquire(int fd){if(!validDirectory(fd,getuid(),true))return false;for(unsigned i=0;i<50;++i){if(flock(fd,LOCK_EX|LOCK_NB)==0)return true;if(errno!=EINTR&&errno!=EWOULDBLOCK&&errno!=EAGAIN)return false;poll(nullptr,0,5);}return false;}
bool readStamp(int fd,Stamp& s,bool created){struct stat st{};if(fd<0||fstat(fd,&st)!=0||!S_ISREG(st.st_mode)||st.st_uid!=getuid()||st.st_nlink!=1||(st.st_mode&07777)!=0600)return false;
 if(created)return st.st_size==0;
 if(st.st_size!=8&&st.st_size!=sizeof(Stamp))return false;
 ssize_t n;do{n=pread(fd,&s,static_cast<std::size_t>(st.st_size),0);}while(n<0&&errno==EINTR);
 return n==st.st_size&&s.failures<=8&&s.pending<=1&&(!s.pending||s.failures>0);
}
bool persist(int fd,const Stamp& s){ssize_t n;do{n=pwrite(fd,&s,sizeof(s),0);}while(n<0&&errno==EINTR);return n==sizeof(s)&&fdatasync(fd)==0;}
std::string name(unsigned tier){return "tier-"+std::to_string(tier)+".stamp";}
int stateDirectory(){if(!ordinary())return -1;Fd run(open("/run",dirFlags));if(!validDirectory(run.value,0,false))return -1;Fd users(openat(run.value,"user",dirFlags));if(!validDirectory(users.value,0,false))return -1;Fd runtime(openat(users.value,std::to_string(getuid()).c_str(),dirFlags));if(!validDirectory(runtime.value,getuid(),true))return -1;if(mkdirat(runtime.value,"syspulse-online",0700)!=0&&errno!=EEXIST)return -1;int fd=openat(runtime.value,"syspulse-online",dirFlags);if(!validDirectory(fd,getuid(),true)){if(fd>=0)close(fd);return -1;}return fd;}
std::optional<std::uint64_t> nowNs(){struct timespec now{};if(clock_gettime(CLOCK_BOOTTIME,&now)!=0||now.tv_sec<0||now.tv_nsec<0||now.tv_nsec>=1000000000L)return {};auto sec=static_cast<std::uint64_t>(now.tv_sec);if(sec>UINT64_MAX/1000000000ULL-1)return {};return sec*1000000000ULL+static_cast<std::uint64_t>(now.tv_nsec);}
}
std::optional<OnlineAttempt> detail::beginOnlineAttemptAt(int directory,unsigned tier,std::uint64_t now){
 if(!ordinary()||tier>=7||!validDirectory(directory,getuid(),true))return {};
 Fd lock(openat(directory,".",dirFlags));if(!acquire(lock.value))return {};
 const auto path=name(tier);int raw=openat(lock.value,path.c_str(),fileFlags|O_CREAT|O_EXCL,0600);bool created=raw>=0;
 if(!created){if(errno!=EEXIST)return {};raw=openat(lock.value,path.c_str(),fileFlags);}Fd file(raw);Stamp s{};
 if(!readStamp(file.value,s,created))return {};
 if(!created&&(now<s.timestamp||now-s.timestamp<delay(tier,s.failures)))return {};
 // Pessimistically charge failure before I/O; abandoned attempts never reset backoff.
 s={now,std::min<std::uint64_t>(8,s.failures+1),1};if(!persist(file.value,s)|| (created&&fsync(lock.value)!=0))return {};
 return OnlineAttempt{tier,now};
}
bool detail::finishOnlineAttemptAt(int directory,OnlineAttempt attempt,bool success){
 if(!ordinary()||attempt.tier>=7||!validDirectory(directory,getuid(),true))return false;
 Fd lock(openat(directory,".",dirFlags));if(!acquire(lock.value))return false;
 Fd file(openat(lock.value,name(attempt.tier).c_str(),fileFlags));Stamp s{};if(!readStamp(file.value,s,false)||s.timestamp!=attempt.stamp||!s.pending)return false;
 s.pending=0;if(success)s.failures=0;return persist(file.value,s);
}
bool detail::reserveOnlineCooldownAt(int directory,unsigned tier,std::uint64_t now){auto attempt=beginOnlineAttemptAt(directory,tier,now);return attempt&&finishOnlineAttemptAt(directory,*attempt,true);}
std::optional<OnlineAttempt> beginOnlineAttempt(unsigned tier){if(tier>=7)return {};Fd state(stateDirectory());auto now=nowNs();return now?detail::beginOnlineAttemptAt(state.value,tier,*now):std::nullopt;}
bool finishOnlineAttempt(OnlineAttempt attempt,bool success){Fd state(stateDirectory());return detail::finishOnlineAttemptAt(state.value,attempt,success);}
bool reserveOnlineCooldown(unsigned tier){auto attempt=beginOnlineAttempt(tier);return attempt&&finishOnlineAttempt(*attempt,true);}
}
