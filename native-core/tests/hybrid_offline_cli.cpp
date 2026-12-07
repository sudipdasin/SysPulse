// SPDX-License-Identifier: GPL-3.0-or-later
// Test only: block socket creation before exec of the real application CLI.
#include "../src/local_socket_policy.hpp"
#include <cerrno>
#include <sys/socket.h>
#include <unistd.h>
#include <iostream>
int main(int argc,char** argv){
    if(argc!=2)return 2;
    if(!getuid())return 77;
    if(!syspulse::native::restrictLocalToolSockets())return 77;
    auto fd=socket(AF_INET,SOCK_STREAM,0);if(fd>=0){close(fd);return 1;}
    if(errno!=EPERM)return 1;
    std::cout<<"Network sockets blocked before executing real CLI.\n"<<std::flush;
    execl(argv[1],argv[1],"--local-system-advice",static_cast<char*>(nullptr));return 1;
}
