// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/update_schedule.hpp"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>
using namespace syspulse::native;
using namespace std::chrono_literals;
int main(int argc,char** argv){unsigned count=0;auto check=[&](bool b){++count;if(!b){std::cerr<<"failed "<<count<<'\n';std::exit(1);}};
    UpdateSchedule::Time start{};UpdateSchedule s(start);
    check(!s.due(start+9s,true,true,true));check(s.due(start+10s,true,true,true));
    for(int mask=0;mask<8;++mask)check(s.due(start+10s,mask&1,mask&2,mask&4)==(mask==7));
    s.attempted(start+10s);check(!s.due(start+6h,true,true,true));check(s.due(start+6h+10s,true,true,true));
    s.enabled(start+20s);check(!s.due(start+29s,true,true,true));check(s.due(start+30s,true,true,true));
    if(!getuid()){check(!automaticUpdateEnabled());check(!setAutomaticUpdateEnabled(true));check(!automaticPublicResearchEnabled());check(!setAutomaticPublicResearchEnabled(true));}
    if(argc==2&&std::string(argv[1])=="--isolated-home"){
        namespace fs=std::filesystem;const auto* pw=getpwuid(getuid());check(getuid()!=0&&pw&&pw->pw_dir);fs::path home=pw->pw_dir;
        check(home.string().rfind("/tmp/sp-guiverify-",0)==0&&fs::is_empty(home));auto flag=home/".syspulse-native-auto-update";
        check(!automaticUpdateEnabled());check(setAutomaticUpdateEnabled(false));check(setAutomaticUpdateEnabled(true));check(automaticUpdateEnabled());check(setAutomaticUpdateEnabled(true));
        struct stat st{};check(!stat(flag.c_str(),&st)&&(st.st_mode&0777)==0600);check(setAutomaticUpdateEnabled(false));check(!automaticUpdateEnabled());
        std::ofstream(home/"personal")<<"keep";fs::create_symlink(home/"personal",flag);check(!automaticUpdateEnabled());check(!setAutomaticUpdateEnabled(true));check(!setAutomaticUpdateEnabled(false));check(fs::file_size(home/"personal")==4);fs::remove(flag);
        std::ofstream(flag)<<"invalid";chmod(flag.c_str(),0600);check(!automaticUpdateEnabled());check(!setAutomaticUpdateEnabled(true));fs::remove(flag);
        check(setAutomaticUpdateEnabled(true));chmod(flag.c_str(),0644);check(!automaticUpdateEnabled());chmod(flag.c_str(),0600);fs::create_hard_link(flag,home/"alias");check(!automaticUpdateEnabled());fs::remove(home/"alias");check(setAutomaticUpdateEnabled(false));
        check(!automaticUpdateEnabled());fs::remove(home/"personal");
        auto web=home/".syspulse-native-public-research";check(!automaticPublicResearchEnabled());check(setAutomaticPublicResearchEnabled(true));check(automaticPublicResearchEnabled());check(!automaticUpdateEnabled());check(!stat(web.c_str(),&st)&&(st.st_mode&0777)==0600);check(setAutomaticPublicResearchEnabled(false));check(!automaticPublicResearchEnabled());
    }
    std::cout<<count<<" update schedule and preference assertions passed\n";
}
