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
 std::string reason;ck(!beginOnlineAttemptAt(d,3,t+step-1,&reason)&&reason.find("local cooldown")!=std::string::npos,"typed cooldown diagnostic"); ck(!beginOnlineAttemptAt(d,3,t+step-1),"legacy cooldown retained");auto a=beginOnlineAttemptAt(d,3,t+step);ck(a.has_value(),"migrate after expiry");ck(finishOnlineAttemptAt(d,*a,false),"failure recorded");ck(!finishOnlineAttemptAt(d,*a,true),"replayed success denied");
 auto current=t+step;std::uint64_t delay=step*2;
 for(unsigned i=0;i<10;++i){ck(!beginOnlineAttemptAt(d,3,current+delay-1),"adaptive lower boundary");current+=delay;auto b=beginOnlineAttemptAt(d,3,current);ck(b.has_value(),"adaptive exact boundary");ck(!finishOnlineAttemptAt(d,*a,true),"stale result denied");a=b;delay=std::min<std::uint64_t>(14400000000000ULL,delay*2);}
 ck(finishOnlineAttemptAt(d,*a,true),"exact success");ck(!beginOnlineAttemptAt(d,3,current+step-1),"base minimum retained");auto reset=beginOnlineAttemptAt(d,3,current+step);ck(reset.has_value(),"success resets delay");ck(finishOnlineAttemptAt(d,*reset,true),"reset completion");
 ck(!finishOnlineAttemptAt(d,{7,t,0,0},true),"unknown slot");
 // Shared Cloudflare quota state across both routes and process restarts.
 using syspulse::native::detail::finishGatewayQuotaAt;
 constexpr std::uint64_t ns=1000000000ULL,day=86400;
 const auto qtime=current+step*2;
 auto q=beginOnlineAttemptAt(d,4,qtime);ck(q.has_value(),"gateway trial");
 auto inflight=beginOnlineAttemptAt(d,5,qtime);ck(inflight.has_value(),"independent in-flight attempt");
 ck(!finishGatewayQuotaAt(d,*q,qtime-1,day-20),"reversed monotonic time");
 ck(!finishGatewayQuotaAt(d,*q,qtime+121*ns,day-20),"stale response timeout");
 ck(finishGatewayQuotaAt(d,*q,qtime+ns,day-20),"typed quota receipt persisted");
 ck(!finishGatewayQuotaAt(d,*q,qtime+2*ns,day-20),"quota replay rejected");
 ck(finishOnlineAttemptAt(d,*inflight,true),"in-flight success cannot clear shared quota");
 ck(!beginOnlineAttemptAt(d,5,qtime+25*ns),"shared block across synthesis route");
 ck(!beginOnlineAttemptAt(d,4,qtime+step-1),"base spacing retained at UTC boundary");
 auto fresh=beginOnlineAttemptAt(d,4,qtime+step);ck(fresh.has_value(),"automatic next consented attempt after renewal");
 ck(finishOnlineAttemptAt(d,*fresh,true),"valid response resets failures");
 auto secondTrial=beginOnlineAttemptAt(d,5,qtime+step);ck(secondTrial.has_value(),"synthesis resumes independently");
 ck(finishGatewayQuotaAt(d,*secondTrial,qtime+step+ns,day+100),"midday quota block");
 const auto end=qtime+step+901*ns;
 ck(!beginOnlineAttemptAt(d,4,end-1),"bounded 15-minute shared recheck");
 auto independent=beginOnlineAttemptAt(d,1,end-1);ck(independent.has_value()==false,"preexisting unsafe file still refused");
 auto other=beginOnlineAttemptAt(d,6,end-1);ck(other.has_value(),"unrelated provider unaffected by shared quota");ck(!finishGatewayQuotaAt(d,*other,end-1,day+100),"non-gateway cannot set shared quota");ck(finishOnlineAttemptAt(d,*other,true),"ordinary other-provider success");
 const auto child=fork();ck(child>=0,"fresh process");if(child==0){int fd=open(folder,O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);auto attempt=beginOnlineAttemptAt(fd,5,end);_exit(attempt&&finishOnlineAttemptAt(fd,*attempt,true)?0:1);}int status{};ck(waitpid(child,&status,0)==child&&WIFEXITED(status)&&WEXITSTATUS(status)==0,"automatic recovery across process restart");
 ck(!beginOnlineAttemptAt(d,5,end+step-1),"recovery is rate limited");
 ck(unlinkat(d,"gateway-quota.stamp",0)==0,"remove quota test fixture");
 ck(symlinkat("tier-4.stamp",d,"gateway-quota.stamp")==0,"malicious quota symlink");
 ck(!beginOnlineAttemptAt(d,4,end+step),"unsafe quota record fails closed");ck(unlinkat(d,"gateway-quota.stamp",0)==0,"remove symlink");
 int bad=openat(d,"gateway-quota.stamp",O_WRONLY|O_CREAT|O_EXCL,0600);ck(bad>=0,"torn quota fixture");ck(write(bad,"bad",3)==3,"torn quota bytes");close(bad);ck(!beginOnlineAttemptAt(d,5,end+step),"torn quota record fails closed");ck(unlinkat(d,"gateway-quota.stamp",0)==0,"remove torn fixture");
 char secondDir[]="/tmp/syspulse-cooldown-other-XXXXXX";ck(mkdtemp(secondDir)!=nullptr,"second fixture");int otherFd=open(secondDir,O_RDONLY|O_DIRECTORY|O_CLOEXEC);ck(otherFd>=0,"second directory");
 const auto stamp=end+step*4;auto origin=beginOnlineAttemptAt(d,4,stamp),replacement=beginOnlineAttemptAt(otherFd,4,stamp);ck(origin&&replacement,"same time independent reservations");
 ck(!finishOnlineAttemptAt(otherFd,*origin,true),"foreign directory completion rejected");ck(!finishGatewayQuotaAt(otherFd,*origin,stamp+1,day+100),"foreign quota completion rejected");
 ck(finishOnlineAttemptAt(otherFd,*replacement,true),"replacement retains own pending attempt");ck(finishOnlineAttemptAt(d,*origin,true),"origin completion valid");close(otherFd);std::filesystem::remove_all(secondDir);
 using syspulse::native::detail::finishProviderQuotaAt;
 const auto pt=stamp+step*2;auto upstream=beginOnlineAttemptAt(d,5,pt);ck(upstream.has_value(),"upstream attempt");
 ck(!finishProviderQuotaAt(d,*upstream,pt-1),"provider quota reversed time");
 ck(!finishProviderQuotaAt(d,*upstream,pt+121*ns),"provider quota stale time");
 ck(finishProviderQuotaAt(d,*upstream,pt+ns),"provider-specific refusal persisted");
 ck(!finishProviderQuotaAt(d,*upstream,pt+2*ns),"provider receipt replay denied");
 ck(!finishOnlineAttemptAt(d,*upstream,true),"stale success cannot clear provider quota");
 auto advisor=beginOnlineAttemptAt(d,4,pt+step);ck(advisor.has_value(),"Gemini quota does not block Workers AI");
 ck(finishOnlineAttemptAt(d,*advisor,true),"advisor completion independent");
 ck(!beginOnlineAttemptAt(d,5,pt+901*ns-1),"upstream deadline enforced");
 auto renewed=beginOnlineAttemptAt(d,5,pt+901*ns);ck(renewed.has_value(),"upstream exact re-entry");
 ck(finishOnlineAttemptAt(d,*renewed,true),"upstream recovery completion");
 ck(!beginOnlineAttemptAt(d,5,pt+901*ns+step-1),"base spacing preserved");
 auto after=beginOnlineAttemptAt(d,5,pt+901*ns+step);ck(after.has_value(),"normal rate resumed");
 ck(finishGatewayQuotaAt(d,*after,pt+901*ns+step+ns,day+100),"shared quota still applies");
 ck(!beginOnlineAttemptAt(d,4,pt+901*ns+step*2),"shared block still enforced");
 ck(unlinkat(d,"provider-quota-5.stamp",0)==0,"provider fixture cleanup");
 ck(symlinkat("tier-5.stamp",d,"provider-quota-5.stamp")==0,"unsafe provider record fixture");
 ck(!beginOnlineAttemptAt(d,5,pt+2000*ns),"unsafe provider state rejected");
 ck(unlinkat(d,"provider-quota-5.stamp",0)==0,"provider symlink removed");
 auto nonGateway=beginOnlineAttemptAt(d,6,pt+2000*ns);ck(nonGateway.has_value(),"non-gateway attempt");
 ck(!finishProviderQuotaAt(d,*nonGateway,pt+2000*ns),"non-gateway cannot set provider quota");
 ck(finishOnlineAttemptAt(d,*nonGateway,true),"non-gateway completion");
 close(d);std::filesystem::remove_all(folder);std::cout<<count<<" cooldown checks passed\n";
}
