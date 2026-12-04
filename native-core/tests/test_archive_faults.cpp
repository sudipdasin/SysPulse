// SPDX-License-Identifier: GPL-3.0-or-later
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#include <signal.h>
#include <cerrno>
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/prctl.h>
namespace syspulse::native {int archiveFaultFixture(char* const[],std::size_t,unsigned,int&,std::string&,bool);}
void ck(bool x,const char* s){if(!x){std::cerr<<s<<'\n';std::exit(1);}}
int main(int argc,char** argv){
 if(argc==2){std::string mode=argv[1];if(mode=="file-limit"){rlimit f{};if(getrlimit(RLIMIT_FSIZE,&f)||f.rlim_cur!=1024||f.rlim_max!=1024)return 9;char path[]="/tmp/sp-filelimit-XXXXXX";int fd=mkstemp(path);if(fd<0)return 9;unlink(path);char data[2048]{};signal(SIGXFSZ,SIG_IGN);const auto first=write(fd,data,sizeof data);const auto second=write(fd,data,1);const int error=errno;close(fd);return first==1024&&second<0&&error==EFBIG?0:9;}if(mode=="silent-descendant"){auto pid=fork();if(pid<0)return 9;if(pid==0){close(1);sleep(30);_exit(9);}return 0;}if(mode=="ok"){return write(1,"abcd",4)==4?0:2;}if(mode=="overflow"){return write(1,"abcde",5)==5?0:2;}if(mode=="no-priv"){return prctl(PR_GET_NO_NEW_PRIVS,0,0,0,0)==1?8:2;}if(mode=="exit"){(void)write(1,"abcd",4);return 7;}if(mode=="signal"){raise(SIGTERM);return 3;}if(mode=="hang"){sleep(30);return 4;}if(mode=="closed-output"){close(1);sleep(30);return 4;}if(mode=="descendant"){if(fork()<0)return 5;sleep(30);return 4;}if(mode=="memory"){void* p=mmap(nullptr,512u*1024u*1024u,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);if(p==MAP_FAILED&&errno==ENOMEM)return 42;return 6;}if(mode=="cpu"){volatile unsigned x=0;for(;;)++x;}return 9;}
 int status{};std::string bytes;char exe[]="/proc/self/exe"; // parent resolves self to exact fixture before exec
 char actual[4096];auto n=readlink(exe,actual,sizeof actual-1);ck(n>0,"self path");actual[n]=0;
 auto run=[&](const char* mode,unsigned ms=3000,bool allow=false){std::string m(mode);char* args[]={actual,m.data(),nullptr};return syspulse::native::archiveFaultFixture(args,4,ms,status,bytes,allow);};
 ck(run("ok")==0&&bytes=="abcd","exact cap success");ck(run("overflow")==2&&bytes.empty(),"overflow rejected");ck(run("exit")==4&&WIFEXITED(status)&&WEXITSTATUS(status)==7&&bytes.empty(),"nonzero rejected");ck(run("signal")==4&&WIFSIGNALED(status)&&WTERMSIG(status)==SIGTERM,"signal rejected");ck(run("memory")==4&&WIFEXITED(status)&&WEXITSTATUS(status)==42,"address-space cap enforced");ck(run("cpu",4000)==4&&WIFSIGNALED(status)&&WTERMSIG(status)==SIGKILL,"CPU cap enforced");
 for(auto mode:{"hang","closed-output","descendant"}){auto before=std::chrono::steady_clock::now();ck(run(mode,200)==3&&bytes.empty(),"wall deadline");ck(std::chrono::steady_clock::now()-before<std::chrono::seconds(2),"bounded timeout");ck(waitpid(-1,&status,WNOHANG)==-1&&errno==ECHILD,"child reaped");}
 ck(run("exit",3000,true)==0&&WIFEXITED(status)&&WEXITSTATUS(status)==7&&bytes=="abcd","SMART nonzero status retained");ck(run("no-priv",3000,true)==0&&WEXITSTATUS(status)==8,"SMART no-new-privileges");ck(run("overflow",3000,true)==2&&bytes.empty(),"SMART output cap");ck(run("hang",200,true)==3&&bytes.empty(),"SMART timeout");
 ck(run("file-limit")==0,"file size cap enforced");
 ck(prctl(PR_SET_CHILD_SUBREAPER,1,0,0,0)==0,"fixture subreaper");
 ck(run("silent-descendant")==0,"leader success retained");
 {int childStatus=0;bool killed=false;for(int i=0;i<200;++i){auto pid=waitpid(-1,&childStatus,WNOHANG);if(pid>0){killed=WIFSIGNALED(childStatus)&&WTERMSIG(childStatus)==SIGKILL;break;}if(pid<0&&errno!=EINTR)break;usleep(5000);}ck(killed,"silent descendant killed before leader PID released");}
 // Missing standard descriptors must not collide with the child pipe.
 int saved=dup(0);close(0);ck(run("ok")==0&&bytes=="abcd","closed stdin handled");if(saved>=0){dup2(saved,0);close(saved);}
 std::cout<<"PASS: exact byte cap, overflow, nonzero, signal, address-space, CPU, three timeout paths, reaping, file limit, silent descendant cleanup, closed stdin\n";
}
