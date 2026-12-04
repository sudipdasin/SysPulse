// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/block_capture.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
namespace fs=std::filesystem;
using namespace syspulse::native;
int main(){
 unsigned checks=0;auto check=[&](bool ok,const char* name){if(!ok)throw std::runtime_error(name);++checks;std::cout<<"PASS: "<<name<<'\n';};
 char tmp[]="/tmp/syspulse-capture-test-XXXXXX";if(!mkdtemp(tmp))return 1;fs::path root(tmp);struct Cleanup{fs::path p;~Cleanup(){std::error_code e;fs::remove_all(p,e);}} cleanup{root};
 auto src=root/"source";const std::string content(1024*1024,'x');std::ofstream(src,std::ios::binary)<<content;
 int fd=open(src.c_str(),O_RDONLY|O_NOFOLLOW|O_CLOEXEC),dir=open(root.c_str(),O_RDONLY|O_DIRECTORY|O_CLOEXEC);struct Fds{int a,b;~Fds(){if(a>=0)close(a);if(b>=0)close(b);}} fds{fd,dir};check(fd>=0&&dir>=0,"fixture fds");
 auto valid=[](){return true;};auto capture=[&](const std::string& name,std::uint64_t size,const std::function<bool()>& revalidate){return detail::captureVerifiedFd(fd,dir,name,size,revalidate);};
 auto result=capture("captured.img",content.size(),valid);
 check(result.published&&result.durable,"actual triple-read capture published");
 check(result.sha256=="8f990ba0b577b51cf009ea049368c16bbda1b21e1b93be07a824758bb253c39b","independent expected SHA256");
 std::ifstream image(root/"captured.img",std::ios::binary);std::string readback((std::istreambuf_iterator<char>(image)),{});check(readback==content,"actual output bytes identical");
 struct stat st{};check(!stat((root/"captured.img").c_str(),&st)&&(st.st_mode&0777)==0600&&st.st_nlink==1,"private output and no staging hard link");
 check(!capture("captured.img",content.size(),valid).published,"existing output refused");
 fs::create_symlink(src,root/"symlink.img");check(!capture("symlink.img",content.size(),valid).published,"output symlink refused");
 check(!capture("../escape",content.size(),valid).published,"output traversal refused");
 check(!capture("empty.img",0,valid).published,"zero-sized input refused");
 check(!capture("short.img",content.size()+1,valid).published&&!fs::exists(root/"short.img"),"short read refuses publication");
 check(!capture("long.img",content.size()-1,valid).published&&!fs::exists(root/"long.img"),"extra source data refuses publication");
 check(!capture("no-consent.img",content.size(),[]{return false;}).published,"initial revalidation failure refuses");
 unsigned calls=0;check(!capture("stale.img",content.size(),[&]{return ++calls<2;}).published&&!fs::exists(root/"stale.img"),"mid-capture revalidation failure refuses");
 calls=0;check(!capture("changed.img",content.size(),[&]{if(++calls==2){std::fstream f(src,std::ios::in|std::ios::out|std::ios::binary);f.put('z');}return true;}).published&&!fs::exists(root/"changed.img"),"actual source mutation between passes detected");
 std::ofstream(src,std::ios::binary|std::ios::trunc)<<content;
 calls=0;check(!capture("late.img",content.size(),[&]{return ++calls<3;}).published&&!fs::exists(root/"late.img"),"final revalidation failure refuses publication");
 bool noStage=true;for(const auto& p:fs::directory_iterator(root))if(p.path().filename().string().rfind(".syspulse-disk-capture-",0)==0)noStage=false;check(noStage,"normal failure cleans staging");
 std::istringstream approval("CAPTURE READ ONLY DISK\n");std::ostringstream output;
 check(runBlockCapture(src.string(),(root/"unsafe.img").string(),approval,output)==2,"public route rejects regular file");
 check(runBlockCapture("/dev/null",(root/"unsafe.img").string(),approval,output)==2,"public route rejects character device");
 check(runBlockCapture("/dev/../null",(root/"unsafe.img").string(),approval,output)==2,"public route rejects source traversal");
 check(!fs::exists(root/"unsafe.img"),"public refusal leaves output absent");
 std::cout<<checks<<" real capture stream/refusal checks passed; no block-device execution claimed\n";
}
