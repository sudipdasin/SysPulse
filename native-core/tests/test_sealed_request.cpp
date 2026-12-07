// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/sealed_request.hpp"
#include <cstdlib>
#include <iostream>
#include <string>
#include <sys/stat.h>
#include <sys/wait.h>
using syspulse::native::detail::sealedRequest;
unsigned checks=0;void ck(bool ok,const char* why){++checks;if(!ok){std::cerr<<why<<'\n';std::exit(1);}}
int main(){
 ck(sealedRequest("")==-1,"empty rejected");ck(sealedRequest(std::string(32769,'x'))==-1,"oversize rejected");ck(sealedRequest(std::string("x\0y",3))==-1,"NUL rejected");
 for(auto n:{1,32768}){std::string bytes(n,'a');int fd=sealedRequest(bytes);ck(fd>=3,"descriptor normalized");ck(fcntl(fd,F_GETFD)&FD_CLOEXEC,"close-on-exec");ck(fcntl(fd,F_GET_SEALS)==(F_SEAL_SEAL|F_SEAL_SHRINK|F_SEAL_GROW|F_SEAL_WRITE),"all seals");struct stat st{};ck(!fstat(fd,&st)&&st.st_size==n,"exact size");std::string readback(n,' ');ck(read(fd,readback.data(),n)==n&&readback==bytes,"exact bytes at offset zero");ck(pwrite(fd,"b",1,0)==-1&&errno==EPERM,"mutation rejected");ck(ftruncate(fd,0)==-1&&errno==EPERM,"shrink rejected");ck(ftruncate(fd,n+1)==-1&&errno==EPERM,"grow rejected");close(fd);}
 auto child=fork();ck(child>=0,"fork");if(child==0){close(0);close(1);close(2);int fd=sealedRequest("{} ");_exit(fd>=3?0:1);}int status=0;ck(waitpid(child,&status,0)==child&&WIFEXITED(status)&&WEXITSTATUS(status)==0,"closed standard descriptors");std::cout<<checks<<" sealed request checks passed\n";
}
