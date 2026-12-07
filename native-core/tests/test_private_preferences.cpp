// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/appearance.hpp"
#include "syspulse/native/gui_scale.hpp"
#include "syspulse/native/update_schedule.hpp"
#include "../src/private_preferences.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <pwd.h>
#include <stdexcept>
#include <sys/file.h>
#include <sys/wait.h>
using namespace syspulse::native;
namespace fs=std::filesystem;
static std::string homePath;
static bool corruptSync=false, corruptDirSync=false, injected=false;
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd){struct stat st{};if(corruptSync&&!injected&&!fstat(fd,&st)&&S_ISREG(st.st_mode)){injected=true;const char bad='X';if(pwrite(fd,&bad,1,0)!=1)std::abort();}if(corruptDirSync&&!injected&&!fstat(fd,&st)&&S_ISDIR(st.st_mode)){injected=true;int f=openat(fd,".syspulse-native-appearance",O_WRONLY|O_NOFOLLOW|O_CLOEXEC);const char bad='X';if(f<0||pwrite(f,&bad,1,0)!=1)std::abort();close(f);}return __real_fsync(fd);}
extern "C" passwd* __wrap_getpwuid(uid_t uid){static passwd pw{};if(uid!=getuid()||homePath.empty())return nullptr;pw.pw_uid=uid;pw.pw_dir=homePath.data();return &pw;}
int main(){if(!getuid()||geteuid()!=getuid())return 77;char temp[]="/tmp/sp-pref-test-XXXXXX";if(!mkdtemp(temp))return 1;homePath=temp;struct Guard{~Guard(){std::error_code ec;fs::remove_all(homePath,ec);}} guard;
 unsigned n=0;auto check=[&](bool ok){++n;if(!ok)throw std::runtime_error("check "+std::to_string(n));};try{
 const fs::path home=homePath,flag=home/".syspulse-native-auto-update",appearance=home/".syspulse-native-appearance",scale=home/".syspulse-native-scale",lock=home/".syspulse-preferences.lock";
 check(!automaticUpdateEnabled());check(setAutomaticUpdateEnabled(false));check(setAutomaticUpdateEnabled(true));check(automaticUpdateEnabled());check(setAutomaticUpdateEnabled(true));check(setAutomaticUpdateEnabled(false));check(!automaticUpdateEnabled());
 check(saveAppearance({AppearanceTheme::Dark,false}));check(loadAppearance().theme==AppearanceTheme::Dark&&!loadAppearance().artwork);check(saveAppearance({AppearanceTheme::Light,true}));check(loadAppearance().theme==AppearanceTheme::Light&&loadAppearance().artwork);
 for(int s:{100,125,150,175,200,0}){check(saveGuiScalePreference(s));check(loadGuiScalePreference()==s);}check(!saveGuiScalePreference(110));
 private_preferences::Fd d(open(home.c_str(),O_RDONLY|O_DIRECTORY|O_CLOEXEC));check(d.n>=0);auto read=private_preferences::readRecord(d.n,appearance.filename().c_str(),8,8);check(read.has_value());check(!private_preferences::publish(d.n,appearance.filename().c_str(),"SPUI120\n",nullptr));check(loadAppearance().theme==AppearanceTheme::Light);
 corruptSync=true;check(!saveAppearance({AppearanceTheme::Dark,true}));corruptSync=false;check(injected);check(loadAppearance().theme==AppearanceTheme::Light);
 injected=false;corruptDirSync=true;check(!saveAppearance({AppearanceTheme::Dark,true}));corruptDirSync=false;check(injected);check(!saveAppearance({AppearanceTheme::Dark,true}));fs::remove(appearance);
 check(!private_preferences::publish(d.n,"oversized",std::string(65,'a'),nullptr));check(!fs::exists(home/"oversized"));
 check(saveAppearance({AppearanceTheme::Dark,true}));check(!private_preferences::publish(d.n,appearance.filename().c_str(),"SPUI110\n",&read->info));check(loadAppearance().theme==AppearanceTheme::Dark);
 for(const auto& item:{appearance,scale}){chmod(item.c_str(),04600);check(!private_preferences::readRecord(d.n,item.filename().c_str(),1,64));check(item==appearance?!saveAppearance({AppearanceTheme::Light,true}):!saveGuiScalePreference(125));chmod(item.c_str(),0600);}
 check(setAutomaticUpdateEnabled(true));chmod(flag.c_str(),04600);check(!automaticUpdateEnabled());check(!setAutomaticUpdateEnabled(true));check(!setAutomaticUpdateEnabled(false));chmod(flag.c_str(),0600);check(setAutomaticUpdateEnabled(false));
 std::ofstream(home/"personal")<<"keep";fs::create_symlink(home/"personal",flag);check(!automaticUpdateEnabled());check(!setAutomaticUpdateEnabled(true));check(!setAutomaticUpdateEnabled(false));check(fs::is_symlink(flag)&&fs::file_size(home/"personal")==4);fs::remove(flag);
 check(setAutomaticUpdateEnabled(true));fs::create_hard_link(flag,home/"alias");check(!automaticUpdateEnabled());check(!setAutomaticUpdateEnabled(false));fs::remove(home/"alias");check(setAutomaticUpdateEnabled(false));
 check(mkfifo(flag.c_str(),0600)==0);check(!automaticUpdateEnabled());check(!setAutomaticUpdateEnabled(true));check(!setAutomaticUpdateEnabled(false));fs::remove(flag);
 std::ofstream(flag)<<"SPAUTO";chmod(flag.c_str(),0600);check(!automaticUpdateEnabled());check(!setAutomaticUpdateEnabled(true));check(!setAutomaticUpdateEnabled(false));check(fs::file_size(flag)==6);fs::remove(flag);
 {private_preferences::Fd held(lockPreferenceWrites(d.n));check(held.n>=0);check(!setAutomaticUpdateEnabled(true));check(!saveAppearance({AppearanceTheme::Light,true}));check(!saveGuiScalePreference(125));}
 chmod(lock.c_str(),04600);check(!setAutomaticUpdateEnabled(true));check(!saveAppearance({AppearanceTheme::Light,true}));chmod(lock.c_str(),0600);
 // Multiple independent processes contend for exactly the same lock while it is held.
 {private_preferences::Fd held(lockPreferenceWrites(d.n));check(held.n>=0);for(int i=0;i<16;++i){pid_t child=fork();check(child>=0);if(!child)_exit(setAutomaticUpdateEnabled(true)?1:0);int status{};check(waitpid(child,&status,0)==child&&WIFEXITED(status)&&WEXITSTATUS(status)==0);}}
 check(!automaticUpdateEnabled());check(setAutomaticUpdateEnabled(true));check(setAutomaticUpdateEnabled(false));
 for(const auto& x:fs::directory_iterator(home))check(x.path().filename().string().rfind(".syspulse-pref-",0)!=0);
 std::cout<<n<<" actual native preference, atomic publication, stale identity, malformed marker and lock checks passed\n";
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
