// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/admin_session.hpp"
#include <array>
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
using namespace syspulse::native;
namespace {
Result run(const AdminRequest& request){
    auto c=commandFor(request.operation,request.argument);if(!c||!c->admin||c->exe!="/usr/bin/pkexec"||c->args.empty()||!adminTrustedExecutable(c->args.front()))return {125,false,"Trusted action unavailable."};
    std::vector<char*> args;for(auto& s:c->args)args.push_back(s.data());args.push_back(nullptr);
    int p[2];if(pipe2(p,O_CLOEXEC))return {125,false,"Cannot create output pipe."};auto child=fork();if(child<0){close(p[0]);close(p[1]);return {125,false,"Cannot start action."};}
    if(child==0){close(p[0]);if(dup2(p[1],1)<0||dup2(p[1],2)<0)_exit(126);close(p[1]);int n=open("/dev/null",O_RDONLY|O_CLOEXEC);if(n<0||dup2(n,0)<0)_exit(126);close(n);execv(args[0],args.data());_exit(127);}
    close(p[1]);Result result{125,false,{}};std::array<char,4096> buf{};for(;;){auto n=read(p[0],buf.data(),buf.size());if(n<0&&errno==EINTR)continue;if(n<=0){if(n<0)result.truncated=true;break;}auto take=std::min<std::size_t>(65536-result.output.size(),static_cast<std::size_t>(n));result.output.append(buf.data(),take);if(take<static_cast<std::size_t>(n))result.truncated=true;}close(p[0]);int status{};pid_t waited;do{waited=waitpid(child,&status,0);}while(waited<0&&errno==EINTR);if(waited==child&&WIFEXITED(status))result.code=WEXITSTATUS(status);return result;
}
}
int main(int argc,char**){
    if(argc!=1||getuid()!=0||geteuid()!=0)return 2;
    // No TTY or public socket; require inherited connected Unix stream on stdin/stdout.
    sockaddr_storage peer{};socklen_t len=sizeof(peer);struct stat a{},b{};
    if(getpeername(0,reinterpret_cast<sockaddr*>(&peer),&len)||peer.ss_family!=AF_UNIX||fstat(0,&a)||fstat(1,&b)||a.st_ino!=b.st_ino||a.st_dev!=b.st_dev)return 2;
    if(clearenv()||setenv("PATH","/usr/bin:/usr/sbin:/bin:/sbin",1)||setenv("HOME","/root",1)||setenv("LC_ALL","C",1)||setenv("DEBIAN_FRONTEND","noninteractive",1)||chdir("/"))return 2;
    umask(0077);
    if(!adminSend(1,"SYSPULSE_NATIVE_ADMIN_V1\n"))return 1;
    std::string frame;while(adminReadLine(0,frame,256,300000)){auto request=parseAdminRequest(frame);if(!request)return 2;if(!adminSendResult(1,run(*request)))return 1;}return 0;
}
