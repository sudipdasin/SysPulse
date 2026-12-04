// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/initramfs_recovery.hpp"
#include <iostream>
#include <sstream>
#include <vector>
#include <filesystem>
#include <unistd.h>
using namespace syspulse::native;
int main(){unsigned checks=0;auto check=[&](bool ok){if(!ok){std::cerr<<"FAIL check "<<checks+1<<'\n';std::exit(1);}++checks;};
const std::string a="kernel/drivers/hid/hid.ko.xz",b="kernel/drivers/usb/usbcore.ko.zst",c="kernel/net/net.ko";
const std::set<std::string> modules{a,b,c};const auto good=a+": "+b+" "+c+"\n"+b+": "+c+"\n"+c+":\n";
check(validModuleDependencies(good,modules));check(validModuleDependencies(c+":\n"+b+":\n"+a+":\n",modules));
for(const auto& bad:std::vector<std::string>{"",good.substr(0,good.size()-1),good+a+":\n",good+"\n",a+":\n",good+"kernel/unknown.ko:\n",a+": "+a+"\n"+b+":\n"+c+":\n",a+": "+b+" "+b+"\n"+b+":\n"+c+":\n",a+": ../bad.ko\n"+b+":\n"+c+":\n",a+": /tmp/bad.ko\n"+b+":\n"+c+":\n",a+":\t"+b+"\n"+b+":\n"+c+":\n",a+":  "+b+"\n"+b+":\n"+c+":\n",a+": \n"+b+":\n"+c+":\n",a+"\n"+b+":\n"+c+":\n",good+std::string("nul\0\n",5),std::string(4*1024*1024+1,'x')})check(!validModuleDependencies(bad,modules));
check(!validModuleDependencies(a+": "+b+"\n"+b+": "+a+"\n"+c+":\n",modules));check(!validModuleDependencies(a+": "+b+"\n"+b+": "+c+"\n"+c+": "+a+"\n",modules));
check(!validModuleDependencies(good,{}));check(!validModuleDependencies(good,{a,b}));check(!validModuleDependencies(good,{a,b,c,"kernel/four.ko"}));
char temp[]="/tmp/SysPulse-boot-recovery-test-XXXXXX";check(mkdtemp(temp)!=nullptr);struct Cleanup{const char* path;~Cleanup(){std::error_code ec;std::filesystem::remove_all(path,ec);}}cleanup{temp};
auto run=[&](const std::string& release,const std::string& path,const std::string& consent){std::istringstream in(consent);std::ostringstream out;return rebuildDriverIndexes(release,path,in,out);};
check(run("../bad",temp,"REBUILD DRIVER INDEXES\n")==2);check(run("6.8.0-test","/boot/SysPulse-boot-recovery-test","REBUILD DRIVER INDEXES\n")==2);check(run("6.8.0-test","/tmp/not-a-recovery-directory","REBUILD DRIVER INDEXES\n")==2);check(run("0.0.0-nonexistent",temp,"REBUILD DRIVER INDEXES\n")==2);check(std::filesystem::is_empty(temp));
std::cout<<checks<<" driver index parser/refusal checks passed\n";}
