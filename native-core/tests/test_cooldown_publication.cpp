// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/online_cooldown.hpp"
#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
namespace fs=std::filesystem;
using namespace syspulse::native::detail;
namespace {unsigned checks=0;int injection=0;bool fired=false;fs::path dir;
void ck(bool b,const char* message){++checks;if(!b){std::cerr<<message<<'\n';std::exit(1);}}
std::string read(const char* name){std::ifstream f(dir/name,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
void put(const fs::path& p,const std::string& content){std::ofstream(p,std::ios::binary)<<content;chmod(p.c_str(),0600);}
void arm(int i){injection=i;fired=false;}
}
extern "C" int __real_fdatasync(int);
extern "C" int __wrap_fdatasync(int fd){
 if(injection&&!fired&&injection!=4&&injection!=8){fired=true;
  if(injection==1){errno=EIO;return -1;}
  if(injection==2)put(dir/"tier-0.stamp","foreign");
  if(injection==3){for(const auto& entry:fs::directory_iterator(dir)){if(entry.path().filename().string().rfind(".cooldown-",0)==0){fs::rename(entry.path(),dir/"pinned");put(entry.path(),"substitute");break;}}}
  if(injection==5)chmod(dir.c_str(),0755);
  if(injection==7){const char bad=0; if(pwrite(fd,&bad,1,8)!=1)std::abort();}
  if(injection==6)put(dir/"tier-1.stamp","unexpected");
 }
 return __real_fdatasync(fd);
}
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd){if(injection==4&&!fired){fired=true;errno=EIO;return -1;}if(injection==8&&!fired){fired=true;put(dir/"tier-0.stamp",std::string(24,'x'));}return __real_fsync(fd);}
int main(){if(getuid()==0)return 77;char path[]="/tmp/sp-cooldown-publish-XXXXXX";ck(mkdtemp(path)!=nullptr,"fixture");dir=path;int d=open(path,O_RDONLY|O_DIRECTORY|O_CLOEXEC);ck(d>=0,"directory");constexpr std::uint64_t t=100000000000ULL,step=80000000000ULL;
 arm(1);ck(!beginOnlineAttemptAt(d,0,t),"new file sync error");ck(fired,"sync injected");ck(!fs::exists(dir/"tier-0.stamp"),"no torn record");ck(fs::is_empty(dir),"clean temp after failure");
 arm(0);auto a=beginOnlineAttemptAt(d,0,t);ck(a.has_value(),"retry after prepublish failure");auto old=read("tier-0.stamp");ck(old.size()==24,"legacy format preserved");
 arm(1);ck(!finishOnlineAttemptAt(d,*a,true),"completion sync error");ck(read("tier-0.stamp")==old,"old reservation intact");
 arm(0);ck(finishOnlineAttemptAt(d,*a,true),"completion retry");old=read("tier-0.stamp");
 arm(2);ck(!beginOnlineAttemptAt(d,0,t+step),"destination change detected");ck(fired&&read("tier-0.stamp")=="foreign","changed record preserved");put(dir/"tier-0.stamp",old);
 arm(3);ck(!beginOnlineAttemptAt(d,0,t+step),"substituted temp rejected");ck(fired&&read("tier-0.stamp")==old,"old record preserved");bool found=false;for(const auto& entry:fs::directory_iterator(dir)){if(entry.path().filename().string().rfind(".cooldown-",0)==0){found=true;ck(read(entry.path().filename().c_str())=="substitute","foreign temp preserved");fs::remove(entry.path());}}ck(found&&fs::exists(dir/"pinned"),"pinned temp preserved");fs::remove(dir/"pinned");
 arm(5);ck(!beginOnlineAttemptAt(d,0,t+step),"directory permission change");ck(read("tier-0.stamp")==old,"permission failure preserves old");chmod(path,0700);
 arm(6);ck(!beginOnlineAttemptAt(d,1,t),"unexpected first record");ck(read("tier-1.stamp")=="unexpected","no overwrite on creation");fs::remove(dir/"tier-1.stamp");
 arm(7);ck(!beginOnlineAttemptAt(d,0,t+step),"same-size staging corruption rejected");ck(fired&&read("tier-0.stamp")==old,"previous reservation preserved after corruption");
 arm(8);ck(!beginOnlineAttemptAt(d,0,t+step),"published bytes corruption denied");ck(fired&&read("tier-0.stamp")==std::string(24,'x'),"uncertain publication retained, not replayed");put(dir/"tier-0.stamp",old);
 arm(4);ck(!beginOnlineAttemptAt(d,0,t+step),"directory sync failure denied");ck(fired&&read("tier-0.stamp").size()==24&&read("tier-0.stamp")!=old,"complete published reservation retained");arm(0);ck(!beginOnlineAttemptAt(d,0,t+step+1),"durability error does not allow immediate retry");
 auto q=beginOnlineAttemptAt(d,4,t);ck(q.has_value(),"quota fixture");arm(1);ck(!finishGatewayQuotaAt(d,*q,t+1,100),"quota write failure");ck(!fs::exists(dir/"gateway-quota.stamp"),"no torn quota");arm(0);ck(finishGatewayQuotaAt(d,*q,t+1,100),"quota completion retry");ck(read("gateway-quota.stamp").size()==8,"legacy quota format");ck(!beginOnlineAttemptAt(d,5,t+step),"shared quota holds");
 ck(beginOnlineAttemptAt(d,5,t+900000000001ULL).has_value(),"normal quota re-entry");for(const auto& entry:fs::directory_iterator(dir))ck(entry.path().filename().string().rfind(".cooldown-",0)!=0,"no abandoned temp after normal paths");close(d);fs::remove_all(dir);std::cout<<checks<<" publication checks passed\n";}
