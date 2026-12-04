// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/admin_session.hpp"
#include "syspulse/native/backup_policy.hpp"
#include <array>
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <deque>
#include <limits.h>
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
using Clock=std::chrono::steady_clock;
struct Deadline {
    Clock::time_point end;
    explicit Deadline(int ms):end(Clock::now()+std::chrono::milliseconds(std::max(0,ms))){}
    bool wait(int fd,short events)const{
        for(;;){
            const auto left=std::chrono::ceil<std::chrono::milliseconds>(end-Clock::now()).count();
            if(left<=0)return false;
            pollfd p{fd,events,0};const int rc=poll(&p,1,static_cast<int>(std::min<long long>(left,INT_MAX)));
            if(rc<0&&errno==EINTR)continue;
            return rc>0&&(p.revents&(events|POLLHUP))&&!(p.revents&(POLLNVAL|POLLERR));
        }
    }
};
bool sendUntil(int fd,std::string_view bytes,const Deadline& deadline){
    while(!bytes.empty()){
        if(!deadline.wait(fd,POLLOUT))return false;
        const auto n=send(fd,bytes.data(),bytes.size(),MSG_NOSIGNAL|MSG_DONTWAIT);
        if(n<0&&(errno==EINTR||errno==EAGAIN||errno==EWOULDBLOCK))continue;
        if(n<=0)return false;
        bytes.remove_prefix(static_cast<std::size_t>(n));
    }return true;
}
bool lineUntil(int fd,std::string& line,std::size_t limit,const Deadline& deadline){
    line.clear();
    for(;;){
        if(!deadline.wait(fd,POLLIN))return false;
        char ch{};const auto n=recv(fd,&ch,1,MSG_DONTWAIT);
        if(n<0&&(errno==EINTR||errno==EAGAIN||errno==EWOULDBLOCK))continue;
        if(n!=1)return false;
        if(ch=='\n')return true;
        if(line.size()>=limit)return false;
        line+=ch;
    }
}
bool exactUntil(int fd,std::string& bytes,std::size_t count,const Deadline& deadline){
    if(count>maxOutput)return false;
    std::string value(count,'\0');std::size_t pos=0;
    while(pos<count){
        if(!deadline.wait(fd,POLLIN))return false;
        const auto n=recv(fd,value.data()+pos,count-pos,MSG_DONTWAIT);
        if(n<0&&(errno==EINTR||errno==EAGAIN||errno==EWOULDBLOCK))continue;
        if(n<=0)return false;
        pos+=static_cast<std::size_t>(n);
    }
    bytes=std::move(value);return true;
}
}
std::optional<AdminRequest> adminRequestFor(const Command& command){
    if(!command.admin||command.exe!="/usr/bin/pkexec")return {};
    for(const auto& route:adminRoutes){std::string arg;if(route.argument){if(command.args.empty())continue;arg=command.args.back();}auto c=commandFor(route.operation,arg);if(c&&c->exe==command.exe&&c->args==command.args&&c->admin==command.admin)return AdminRequest{route.operation,arg};}return {};
}
bool adminTrustedExecutable(const std::string& path){
    if(path.find('\0')!=path.npos||(path.rfind("/usr/bin/",0)!=0&&path.rfind("/usr/sbin/",0)!=0))return false;
    // Refuse traversal and nested input paths. Symlink targets must also remain
    // within root-owned, non-writable system directories.
    const std::filesystem::path requested(path);
    if(requested.parent_path()!="/usr/bin"&&requested.parent_path()!="/usr/sbin")return false;
    // Walk every component including symlink hops. Merely checking realpath's
    // final directories misses a writable intermediate link in the original chain.
    std::deque<std::filesystem::path> pending;
    auto prepend=[&](const std::filesystem::path& p){
        for(auto it=p.end();it!=p.begin();){--it;if(*it!="/")pending.push_front(*it);}
    };
    prepend(requested);std::filesystem::path current("/");unsigned hops=0,steps=0;
    struct stat st{};
    if(lstat("/",&st)||!S_ISDIR(st.st_mode)||st.st_uid!=0||(st.st_mode&0022))return false;
    while(!pending.empty()){
        if(++steps>512)return false;
        auto part=pending.front();pending.pop_front();
        if(part=="."||part.empty())continue;
        if(part==".."){current=current.parent_path();continue;}
        auto next=current/part;
        if(lstat(next.c_str(),&st)||st.st_uid!=0)return false;
        if(S_ISLNK(st.st_mode)){
            if(++hops>40)return false;
            char link[PATH_MAX];const auto n=readlink(next.c_str(),link,sizeof(link));
            if(n<=0||static_cast<std::size_t>(n)>=sizeof(link))return false;
            const std::filesystem::path dest(std::string(link,static_cast<std::size_t>(n)));
            if(dest.is_absolute())current="/";
            prepend(dest);continue;
        }
        if(st.st_mode&0022)return false;
        if(!pending.empty()){if(!S_ISDIR(st.st_mode))return false;current=next;continue;}
        return S_ISREG(st.st_mode)&&next.string().rfind("/usr/",0)==0&&access(next.c_str(),X_OK)==0;
    }
    return false;
}
bool adminSend(int fd,std::string_view bytes,int timeoutMs){return sendUntil(fd,bytes,Deadline(timeoutMs));}
bool adminReadLine(int fd,std::string& line,std::size_t limit,int timeoutMs){return lineUntil(fd,line,limit,Deadline(timeoutMs));}
bool adminReadExact(int fd,std::string& bytes,std::size_t count,int timeoutMs){return exactUntil(fd,bytes,count,Deadline(timeoutMs));}
bool adminSendResult(int fd,const Result& r,int timeoutMs){
    if(r.code<0||r.code>255||r.output.size()>maxOutput)return false;
    const Deadline deadline(timeoutMs);
    return sendUntil(fd,std::to_string(r.code)+" "+(r.truncated?"1":"0")+" "+std::to_string(r.output.size())+"\n",deadline)&&sendUntil(fd,r.output,deadline);
}
std::optional<Result> adminReceiveResult(int fd,int timeoutMs){
    const Deadline deadline(timeoutMs);std::string line;
    if(!lineUntil(fd,line,32,deadline))return {};
    auto a=line.find(' '),b=a==line.npos?line.npos:line.find(' ',a+1);
    if(a==line.npos||b!=a+2||b+1>=line.size()||(line[a+1]!='0'&&line[a+1]!='1'))return {};
    unsigned code=0,count=0;auto c=std::from_chars(line.data(),line.data()+a,code);auto n=std::from_chars(line.data()+b+1,line.data()+line.size(),count);
    if(c.ec!=std::errc{}||c.ptr!=line.data()+a||n.ec!=std::errc{}||n.ptr!=line.data()+line.size()||code>255||count>maxOutput)return {};
    Result r{static_cast<int>(code),line[a+1]=='1',{}};
    if(!exactUntil(fd,r.output,count,deadline))return {};
    return r;
}
void AdminSession::disconnect() noexcept{if(fd_>=0){shutdown(fd_,SHUT_RDWR);close(fd_);fd_=-1;}if(pid_>0){auto child=pid_;pid_=-1;try{std::thread([child]{while(waitpid(child,nullptr,0)<0&&errno==EINTR){};}).detach();}catch(...){(void)waitpid(child,nullptr,WNOHANG);}}lifecycle_.disconnected();}
AdminSession::~AdminSession(){disconnect();}
bool AdminSession::connected()const noexcept{if(!ready()||fd_<0)return false;pollfd p{fd_,POLLIN,0};return poll(&p,1,0)==0;}
bool AdminSession::lock()noexcept{if(uncertain()){disconnect();return false;}if(!lifecycle_.lock())return false;disconnect();return true;}
Result AdminSession::execute(const AdminRequest& request,bool allowAuthenticate){
    auto frame=encodeAdminRequest(request);if(!frame||getuid()==0||getuid()!=geteuid())return {125,false,"Administrator request refused."};
    if(uncertain())return {125,false,"Previous outcome uncertain. Inspect system state, then close and reopen SysPulse."};
    // Idle broker expiry or exit is detected before dispatch; never retry a sent request.
    if(ready()&&!connected())disconnect();
    if(!ready()&&!allowAuthenticate)return {125,false,"Reviewed administrator session expired; no action executed."};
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
    std::string appBackup;
    if(requiresSystemSnapshot(request.operation)&&!backupApplicationState(appBackup))return {125,false,"Mandatory SysPulse state backup failed. No critical change dispatched."};
    if(!lifecycle_.dispatch(request)){disconnect();return {125,false,"Request refused."};}
    if(adminSend(fd_,*frame+"\n")){auto r=adminReceiveResult(fd_);if(r&&lifecycle_.reply()){if(!appBackup.empty()){const auto prefix="Verified app state backup: "+appBackup+"\n";if(prefix.size()+r->output.size()>maxOutput){r->output.resize(maxOutput-prefix.size());r->truncated=true;}r->output=prefix+r->output;}return *r;}}
    disconnect();return {125,false,"Administrator connection interrupted or timed out. Outcome uncertain; inspect system state. No automatic retry."};
}
}
