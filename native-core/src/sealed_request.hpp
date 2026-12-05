// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cerrno>
#include <fcntl.h>
#include <string_view>
#include <sys/mman.h>
#include <unistd.h>
namespace syspulse::native::detail {
// Immutable, anonymous request bytes; never overlap standard descriptors.
inline int sealedRequest(std::string_view bytes){
 if(bytes.empty()||bytes.size()>32768||bytes.find('\0')!=bytes.npos)return -1;
 int raw=memfd_create("syspulse-request",MFD_CLOEXEC|MFD_ALLOW_SEALING);if(raw<0)return -1;
 int fd=fcntl(raw,F_DUPFD_CLOEXEC,3);close(raw);if(fd<0)return -1;
 while(!bytes.empty()){auto n=write(fd,bytes.data(),bytes.size());if(n<0&&errno==EINTR)continue;if(n<=0){close(fd);return -1;}bytes.remove_prefix(static_cast<std::size_t>(n));}
 constexpr int seals=F_SEAL_WRITE|F_SEAL_GROW|F_SEAL_SHRINK|F_SEAL_SEAL;
 if(fcntl(fd,F_ADD_SEALS,seals)<0||fcntl(fd,F_GET_SEALS)!=seals||lseek(fd,0,SEEK_SET)!=0){close(fd);return -1;}
 return fd;
}
}
