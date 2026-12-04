// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/child_capture.hpp"
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <iostream>
#include <sys/wait.h>
#include <unistd.h>
using namespace syspulse::native;
unsigned count=0;
void check(bool value){++count;if(!value){std::cerr<<"failed child capture check "<<count<<'\n';std::exit(1);}}
std::string collect(CapturedChild c,int expected){std::string data;char b[1024];for(;;){auto n=read(c.fd,b,sizeof b);if(n<0&&errno==EINTR)continue;if(n<0&&(errno==EAGAIN||errno==EWOULDBLOCK)){usleep(1000);continue;}check(n>=0);if(!n)break;data.append(b,static_cast<std::size_t>(n));}close(c.fd);int s=0;check(waitpid(c.pid,&s,0)==c.pid&&WIFEXITED(s)&&WEXITSTATUS(s)==expected);return data;}
int main(){
    check(!spawnCaptured("/nonexistent/syspulse-fixture",{},false));check(!spawnCaptured("./local-executable",{},false));check(!spawnCaptured("printf",{},false));check(!spawnCaptured(std::string("/bin/printf\0suffix",18),{},false));
    check(!spawnCaptured("/usr/bin/printf",{std::string("a\0b",3)},false));
    int fd=open("/dev/null",O_RDONLY);check(fd>=3);int sentinel=fcntl(fd,F_DUPFD,100);close(fd);check(sentinel>=100);
    const std::string script="import os,sys; assert os.read(0,1)==b''; assert os.environ['LC_ALL']=='C'; assert os.environ['SYSTEMD_COLORS']=='0'; assert not os.path.exists('/proc/self/fd/"+std::to_string(sentinel)+"'); print('stdout'); print('stderr',file=sys.stderr); sys.exit(7)";
    for(bool nonblocking:{false,true}){auto child=spawnCaptured("/usr/bin/python3",{"-I","-c",script},nonblocking);check(child.has_value());auto output=collect(*child,7);check(output.find("stdout\n")!=output.npos&&output.find("stderr\n")!=output.npos);}
    close(sentinel);
    // In disposable child harnesses, exercise every combination of closed stdio.
    for(unsigned mask=0;mask<8;++mask){const auto pid=fork();check(pid>=0);if(pid==0){for(int i=0;i<3;++i)if(mask&(1u<<i))close(i);auto child=spawnCaptured("/usr/bin/printf",{"%s","exact bytes"},false);if(!child||child->fd<3)_exit(3);auto data=collect(*child,0);_exit(data=="exact bytes"?0:4);}int s=0;check(waitpid(pid,&s,0)==pid&&WIFEXITED(s)&&WEXITSTATUS(s)==0);}
    std::cout<<count<<" parent checks plus eight closed-standard-descriptor harnesses passed\n";
}
