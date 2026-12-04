// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/initramfs_recovery.hpp"
#include <iostream>
#include <string>
#include <vector>
#include <sstream>
#include <filesystem>
#include <sys/stat.h>
#include <unistd.h>
using namespace syspulse::native;
int main(){unsigned n=0;auto check=[&](bool b){++n;if(!b){std::cerr<<"FAIL "<<n<<'\n';std::exit(1);}};
 const std::string rel="6.8.0-test",dep="usr/lib/modules/"+rel+"/modules.dep",valid=".\ninit\nscripts/local\n"+dep+"\n";
 check(validInitramfsListing(valid,rel));check(validInitramfsListing("./init\n./scripts/local\n./lib/modules/"+rel+"/modules.dep\n",rel));
 for(const auto& bad:std::vector<std::string>{"", "init\n", "init\nscripts/local\n",valid+"init\n",valid+dep+"\n",valid+"scripts/local\n",valid+"../bad\n",valid+"a/..\n",valid+"./\n",valid+"bad\tname\n",valid+"/absolute\n",valid+"bad\r\n",valid+"\n",valid+"tail",valid+std::string("nul\0\n",5),valid+std::string(4097,'x')+"\n",std::string(4*1024*1024+1,'x')})check(!validInitramfsListing(bad,rel));
 check(!validInitramfsListing(valid,"6.8.0-other"));check(!validInitramfsListing(valid,"../bad"));
 auto run=[&](std::string r,std::string d,std::string c){std::istringstream i(c);std::ostringstream o;return rebuildInitramfs(r,d,i,o);};
 check(run("../bad","/tmp/SysPulse-boot-recovery-test","REBUILD INITRAMFS\n")==2);check(run(rel,"/boot/SysPulse-boot-recovery-test","REBUILD INITRAMFS\n")==2);check(run(rel,"/tmp/invalid","REBUILD INITRAMFS\n")==2);
 char path[]="/tmp/SysPulse-boot-recovery-test-XXXXXX";check(mkdtemp(path)!=nullptr);struct Cleanup{const char* p;~Cleanup(){std::error_code e;std::filesystem::remove_all(p,e);}}clean{path};check(run("0.0.0-nonexistent",path,"REBUILD INITRAMFS\n")==2);check(std::filesystem::is_empty(path));
 std::cout<<n<<" initramfs structure and refusal checks passed.\n";
}
