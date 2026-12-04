// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/online_cooldown.hpp"
#include <cstdlib>
#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <fcntl.h>
#include <filesystem>
#include <iostream>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
using syspulse::native::detail::reserveOnlineCooldownAt;
namespace {unsigned count=0;void ck(bool x,const char* why){++count;if(!x){std::cerr<<why<<'\n';std::exit(1);}}}
int main(){
 if(getuid()==0)return 77;
 char folder[]="/tmp/syspulse-cooldown-fixture-XXXXXX";ck(mkdtemp(folder)!=nullptr,"fixture");
 const int d=open(folder,O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);ck(d>=0,"open fixture");
 constexpr std::uint64_t t=100000000000ULL,step=80000000000ULL;
 ck(reserveOnlineCooldownAt(d,0,t),"first admission");
 ck(!reserveOnlineCooldownAt(d,0,t+step-1),"80-second bound");
 ck(!reserveOnlineCooldownAt(d,0,t-1),"future timestamp denied");
 ck(reserveOnlineCooldownAt(d,0,t+step),"exact expiry");
 ck(reserveOnlineCooldownAt(d,1,t),"separate tier");
 ck(reserveOnlineCooldownAt(d,4,t),"Cloudflare advisor");ck(reserveOnlineCooldownAt(d,6,t),"Horde catalog separate slot");ck(!reserveOnlineCooldownAt(d,7,t),"unknown tier");
 int admitted=0;pid_t children[8];for(auto& child:children){child=fork();ck(child>=0,"fork");if(child==0)_exit(reserveOnlineCooldownAt(d,2,t)?0:1);}
 for(auto child:children){int s{};ck(waitpid(child,&s,0)==child&&WIFEXITED(s),"reap");if(WEXITSTATUS(s)==0)++admitted;}ck(admitted==1,"exactly one cross-process reservation");ck(!reserveOnlineCooldownAt(d,2,t+3600000000000ULL-1),"Kilo hour cooldown");ck(reserveOnlineCooldownAt(d,2,t+3600000000000ULL),"Kilo expiry");
 ck(symlinkat("tier-0.stamp",d,"tier-3.stamp")==0,"symlink fixture");ck(!reserveOnlineCooldownAt(d,3,t),"symlink rejected");ck(unlinkat(d,"tier-3.stamp",0)==0,"unlink fixture");
 ck(mkfifoat(d,"tier-3.stamp",0600)==0,"fifo fixture");ck(!reserveOnlineCooldownAt(d,3,t),"fifo rejected");ck(unlinkat(d,"tier-3.stamp",0)==0,"unlink fifo");
 ck(linkat(d,"tier-0.stamp",d,"tier-3.stamp",0)==0,"hardlink fixture");ck(!reserveOnlineCooldownAt(d,3,t+step*2),"hardlink rejected");ck(unlinkat(d,"tier-3.stamp",0)==0,"unlink hardlink");
 int malformed=openat(d,"tier-3.stamp",O_WRONLY|O_CREAT|O_EXCL,0600);ck(malformed>=0,"malformed fixture");ck(write(malformed,"bad",3)==3,"malformed bytes");close(malformed);ck(!reserveOnlineCooldownAt(d,3,t),"malformed stamp rejected");ck(unlinkat(d,"tier-3.stamp",0)==0,"remove malformed");
 ck(fchmodat(d,"tier-1.stamp",0644,0)==0,"permissive fixture");ck(!reserveOnlineCooldownAt(d,1,t+step),"permissive file rejected");ck(fchmod(d,0755)==0,"permissive dir");ck(!reserveOnlineCooldownAt(d,5,t),"permissive directory rejected");ck(fchmod(d,0700)==0,"restore private dir");
 ck(reserveOnlineCooldownAt(d,5,t),"synthesis separate slot");int legacy=openat(d,"tier-3.stamp",O_WRONLY|O_CREAT|O_EXCL,0600);ck(legacy>=0,"legacy fixture");ck(write(legacy,&t,sizeof(t))==sizeof(t),"legacy bytes");close(legacy);
 using syspulse::native::detail::beginOnlineAttemptAt;using syspulse::native::detail::finishOnlineAttemptAt;
 ck(!beginOnlineAttemptAt(d,3,t+step-1),"legacy cooldown retained");auto a=beginOnlineAttemptAt(d,3,t+step);ck(a.has_value(),"migrate after expiry");ck(finishOnlineAttemptAt(d,*a,false),"failure recorded");ck(!finishOnlineAttemptAt(d,*a,true),"replayed success denied");
 auto current=t+step;std::uint64_t delay=step*2;
 for(unsigned i=0;i<10;++i){ck(!beginOnlineAttemptAt(d,3,current+delay-1),"adaptive lower boundary");current+=delay;auto b=beginOnlineAttemptAt(d,3,current);ck(b.has_value(),"adaptive exact boundary");ck(!finishOnlineAttemptAt(d,*a,true),"stale result denied");a=b;delay=std::min<std::uint64_t>(14400000000000ULL,delay*2);}
 ck(finishOnlineAttemptAt(d,*a,true),"exact success");ck(!beginOnlineAttemptAt(d,3,current+step-1),"base minimum retained");auto reset=beginOnlineAttemptAt(d,3,current+step);ck(reset.has_value(),"success resets delay");ck(finishOnlineAttemptAt(d,*reset,true),"reset completion");
 ck(!finishOnlineAttemptAt(d,{7,t},true),"unknown slot");
 close(d);std::filesystem::remove_all(folder);std::cout<<count<<" cooldown checks passed\n";
}
