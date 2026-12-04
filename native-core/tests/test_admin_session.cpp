// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/admin_session.hpp"
#include <cstdlib>
#include <iostream>
#include <sys/socket.h>
#include <unistd.h>
#include <thread>
#include <chrono>
using namespace syspulse::native;
int main(){unsigned checks=0;auto check=[&](bool b){++checks;if(!b){std::cerr<<"failed "<<checks<<'\n';std::exit(1);}};
 for(auto r:adminRoutes){auto a=r.argument?(r.id=="recover-usb-power"?std::string("1-2:")+std::string(64,'a')+":on":r.id=="recover-dns-cache"?std::string(32,'a')+":example.org":r.id=="recover-stock-service"?std::string("4:")+std::string(64,'a'):r.id.find("service-")==0?std::string("example.service"):std::string(64,'a')):std::string{};auto c=commandFor(r.operation,a);check(c.has_value());auto req=adminRequestFor(*c);check(req&&req->operation==r.operation&&req->argument==a);c->args.push_back("--help");check(!adminRequestFor(*c));}
 check(!adminRequestFor({"/usr/bin/pkexec",{"/bin/sh"},true}));check(!adminRequestFor(*commandFor(Operation::Audit)));check(!adminTrustedExecutable("/tmp/executable"));
 int f[2];check(socketpair(AF_UNIX,SOCK_STREAM,0,f)==0);std::string blob(65536,'x');blob[2]='\0';blob[3]='\n';
 std::thread writer([&]{if(!adminSendResult(f[1],{0,true,blob}))std::abort();close(f[1]);});auto result=adminReceiveResult(f[0]);check(result&&result->code==0&&result->truncated&&result->output==blob);writer.join();check(!adminReceiveResult(f[0]));close(f[0]);
 for(auto s:{"256 0 1\nx","0 2 1\nx","0 0 65537\n","0 0 5\nx","0 0 0 trailing\n","+1 0 0\n","0 0 -1\n","123456789012345678901234567890123456\n"}){check(socketpair(AF_UNIX,SOCK_STREAM,0,f)==0);check(adminSend(f[1],s));close(f[1]);check(!adminReceiveResult(f[0]));close(f[0]);}
 check(socketpair(AF_UNIX,SOCK_STREAM,0,f)==0);std::string line;check(!adminReadLine(f[0],line,32,20));check(adminSend(f[1],"hello\n"));check(adminReadLine(f[0],line,32,100)&&line=="hello");close(f[0]);check(!adminSend(f[1],"closed"));close(f[1]);
 // Missing header, partial body, and delayed header share one absolute deadline.
 using namespace std::chrono;
 check(socketpair(AF_UNIX,SOCK_STREAM,0,f)==0);auto began=steady_clock::now();check(!adminReceiveResult(f[0],40));check(steady_clock::now()-began<seconds(2));close(f[0]);close(f[1]);
 check(socketpair(AF_UNIX,SOCK_STREAM,0,f)==0);check(adminSend(f[1],"0 0 4\nx"));began=steady_clock::now();check(!adminReceiveResult(f[0],40));check(steady_clock::now()-began<seconds(2));close(f[0]);close(f[1]);
 check(socketpair(AF_UNIX,SOCK_STREAM,0,f)==0);std::string unchanged="original";check(adminSend(f[1],"x"));check(!adminReadExact(f[0],unchanged,4,40));check(unchanged=="original");close(f[0]);close(f[1]);
 check(socketpair(AF_UNIX,SOCK_STREAM,0,f)==0);int tiny=1024;check(setsockopt(f[0],SOL_SOCKET,SO_SNDBUF,&tiny,sizeof(tiny))==0);began=steady_clock::now();check(!adminSendResult(f[0],{0,false,blob},40));check(steady_clock::now()-began<seconds(2));close(f[0]);close(f[1]);
 check(socketpair(AF_UNIX,SOCK_STREAM,0,f)==0);std::thread slow([&]{std::this_thread::sleep_for(milliseconds(60));(void)adminSend(f[1],"0 0 1\n");std::this_thread::sleep_for(milliseconds(100));(void)adminSend(f[1],"x");});check(!adminReceiveResult(f[0],120));slow.join();close(f[0]);close(f[1]);
 check(!adminTrustedExecutable("/usr/bin/../bin/true"));check(!adminTrustedExecutable(std::string("/usr/bin/true\0extra",19)));check(adminTrustedExecutable("/usr/bin/true"));check(adminTrustedExecutable("/usr/bin/sh"));check(!adminTrustedExecutable("/usr/bin/../sbin/true"));
 Job job;check(job.adminStatus()=="Admin: locked");check(job.lockAdmin());if(getuid()==0)check(!job.start(*commandFor(Operation::PreviewClean)));
 else if(!adminTrustedExecutable("/usr/bin/pkexec")||!adminTrustedExecutable("/usr/bin/syspulse-native-admin-session")){check(job.start(*commandFor(Operation::PreviewClean)));check(job.adminStatus()=="Admin: working");std::optional<Result> r;for(int i=0;i<100&&!r;++i){r=job.poll();if(!r)std::this_thread::sleep_for(std::chrono::milliseconds(10));}check(r&&r->code==125&&r->output.find("No action executed")!=std::string::npos);check(job.adminStatus()=="Admin: locked");}
 std::cout<<checks<<" integrated broker routing/framing checks passed\n";
}
