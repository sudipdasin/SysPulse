// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/admin_session.hpp"
#include <array>
#include <cerrno>
#include <chrono>
#include <charconv>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
extern char** environ;
namespace syspulse::native {
namespace {
constexpr std::string_view hello="SYSPULSE_NATIVE_ADMIN_V1";
constexpr std::size_t maxOutput=65536;
bool waitReadable(int fd,int ms){pollfd p{fd,POLLIN,0};int rc;do{rc=poll(&p,1,ms);}while(rc<0&&errno==EINTR);return rc>0&&(p.revents&(POLLIN|POLLHUP));}
}
std::optional<AdminRequest> adminRequestFor(const Command& command){
    if(!command.admin||command.exe!="/usr/bin/pkexec")return {};
    for(const auto& route:adminRoutes){std::string arg;if(route.argument){if(command.args.empty())continue;arg=command.args.back();}auto c=commandFor(route.operation,arg);if(c&&c->exe==command.exe&&c->args==command.args&&c->admin==command.admin)return AdminRequest{route.operation,arg};}return {};
}
bool adminTrustedExecutable(const std::string& path){
    if(path.rfind("/usr/bin/",0)!=0&&path.rfind("/usr/sbin/",0)!=0)return false;
    struct stat s{};if(stat(path.c_str(),&s)||!S_ISREG(s.st_mode)||s.st_uid!=0||(s.st_mode&0022)||access(path.c_str(),X_OK))return false;
    for(auto p:{"/","/usr","/usr/bin","/usr/sbin"})if(stat(p,&s)||!S_ISDIR(s.st_mode)||s.st_uid!=0||(s.st_mode&0022))return false;
    return true;
}
bool adminSend(int fd,std::string_view bytes){while(!bytes.empty()){auto n=send(fd,bytes.data(),bytes.size(),MSG_NOSIGNAL);if(n<0&&errno==EINTR)continue;if(n<=0)return false;bytes.remove_prefix(static_cast<std::size_t>(n));}return true;}
bool adminReadLine(int fd,std::string& line,std::size_t limit,int timeoutMs){
    line.clear();const auto start=std::chrono::steady_clock::now();
    for(;;){int remaining=-1;if(timeoutMs>=0){auto elapsed=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-start).count();if(elapsed>=timeoutMs)return false;remaining=timeoutMs-static_cast<int>(elapsed);}if(!waitReadable(fd,remaining))return false;char ch;auto n=recv(fd,&ch,1,0);if(n<0&&errno==EINTR)continue;if(n!=1)return false;if(ch=='\n')return true;if(line.size()>=limit)return false;line+=ch;}
}
bool adminReadExact(int fd,std::string& bytes,std::size_t count){if(count>maxOutput)return false;bytes.resize(count);std::size_t pos=0;while(pos<count){auto n=recv(fd,bytes.data()+pos,count-pos,0);if(n<0&&errno==EINTR)continue;if(n<=0)return false;pos+=static_cast<std::size_t>(n);}return true;}
bool adminSendResult(int fd,const Result& r){if(r.code<0||r.code>255||r.output.size()>maxOutput)return false;return adminSend(fd,std::to_string(r.code)+" "+(r.truncated?"1":"0")+" "+std::to_string(r.output.size())+"\n")&&adminSend(fd,r.output);}
std::optional<Result> adminReceiveResult(int fd){std::string line;if(!adminReadLine(fd,line,32))return {};auto a=line.find(' '),b=a==line.npos?line.npos:line.find(' ',a+1);if(a==line.npos||b!=a+2||b+1>=line.size()||(line[a+1]!='0'&&line[a+1]!='1'))return {};unsigned code=0,count=0;auto c=std::from_chars(line.data(),line.data()+a,code);auto n=std::from_chars(line.data()+b+1,line.data()+line.size(),count);if(c.ec!=std::errc{}||c.ptr!=line.data()+a||n.ec!=std::errc{}||n.ptr!=line.data()+line.size()||code>255||count>maxOutput)return {};Result r{static_cast<int>(code),line[a+1]=='1',{}};if(!adminReadExact(fd,r.output,count))return {};return r;}
void AdminSession::disconnect() noexcept{if(fd_>=0){shutdown(fd_,SHUT_RDWR);close(fd_);fd_=-1;}if(pid_>0){auto child=pid_;pid_=-1;try{std::thread([child]{while(waitpid(child,nullptr,0)<0&&errno==EINTR){};}).detach();}catch(...){(void)waitpid(child,nullptr,WNOHANG);}}lifecycle_.disconnected();}
AdminSession::~AdminSession(){disconnect();}
bool AdminSession::connected()const noexcept{if(!ready()||fd_<0)return false;pollfd p{fd_,POLLIN,0};return poll(&p,1,0)==0;}
bool AdminSession::lock()noexcept{if(uncertain()){disconnect();return false;}if(!lifecycle_.lock())return false;disconnect();return true;}
Result AdminSession::execute(const AdminRequest& request){
    auto frame=encodeAdminRequest(request);if(!frame||getuid()==0||getuid()!=geteuid())return {125,false,"Administrator request refused."};
    if(uncertain())return {125,false,"Previous outcome uncertain. Inspect system state, then close and reopen SysPulse."};
    // Idle broker expiry or exit is detected before dispatch; never retry a sent request.
    if(ready()&&!connected())disconnect();
    if(!ready()){
        constexpr char auth[]="/usr/bin/pkexec",helper[]="/usr/bin/syspulse-native-admin-session";
        if(!adminTrustedExecutable(auth)||!adminTrustedExecutable(helper))return {125,false,"PolicyKit or installed native administrator helper unavailable. No action executed."};
        if(!lifecycle_.beginAuthentication())return {125,false,"Authorization state refused."};
        int fds[2];if(socketpair(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0,fds)){disconnect();return {125,false,"Cannot create private authorization channel."};}
        // GUI has standard descriptors, but duplicate above them defensively.
        int a=fcntl(fds[0],F_DUPFD_CLOEXEC,3),b=fcntl(fds[1],F_DUPFD_CLOEXEC,3);close(fds[0]);close(fds[1]);
        if(a<0||b<0){if(a>=0)close(a);if(b>=0)close(b);disconnect();return {125,false,"Cannot allocate authorization descriptors."};}
        posix_spawn_file_actions_t actions;int rc=posix_spawn_file_actions_init(&actions);const bool initialized=rc==0;
        if(!rc)rc=posix_spawn_file_actions_adddup2(&actions,b,0);
        if(!rc)rc=posix_spawn_file_actions_adddup2(&actions,b,1);
        if(!rc)rc=posix_spawn_file_actions_addopen(&actions,2,"/dev/null",O_WRONLY,0);
        if(!rc)rc=posix_spawn_file_actions_addclosefrom_np(&actions,3);
        char option[]="--disable-internal-agent";char* argv[]={const_cast<char*>(auth),option,const_cast<char*>(helper),nullptr};pid_t child=-1;
        if(!rc)rc=posix_spawn(&child,auth,&actions,nullptr,argv,environ);
        if(initialized)posix_spawn_file_actions_destroy(&actions);
        close(b);
        if(rc){close(a);disconnect();return {125,false,"Cannot start desktop authorization."};}
        fd_=a;pid_=child;std::string line;if(!adminReadLine(fd_,line,128,90000)||line!=hello||!lifecycle_.authenticated()){disconnect();return {125,false,"Authorization denied, cancelled or unavailable. No action executed."};}
    }
    if(!lifecycle_.dispatch(request)){disconnect();return {125,false,"Request refused."};}
    if(adminSend(fd_,*frame+"\n")){auto r=adminReceiveResult(fd_);if(r&&lifecycle_.reply())return *r;}
    disconnect();return {125,false,"Administrator connection interrupted. Outcome uncertain; inspect system state. No automatic retry."};
}
}
