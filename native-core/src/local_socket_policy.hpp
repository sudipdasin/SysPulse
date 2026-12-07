// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#if defined(__linux__) && defined(__x86_64__)
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <cstddef>
#include <cerrno>
#endif
namespace syspulse::native {
// Local tools only. Restricts new sockets and io_uring, not a general filesystem sandbox.
inline bool restrictLocalToolSockets([[maybe_unused]] bool allowPrivateSocketpair=false){
#if defined(__linux__) && defined(__x86_64__)
 sock_filter code[]={
  BPF_STMT(BPF_LD|BPF_W|BPF_ABS,offsetof(seccomp_data,arch)),
  BPF_JUMP(BPF_JMP|BPF_JEQ|BPF_K,AUDIT_ARCH_X86_64,1,0),
  BPF_STMT(BPF_RET|BPF_K,SECCOMP_RET_KILL_PROCESS),
  BPF_STMT(BPF_LD|BPF_W|BPF_ABS,offsetof(seccomp_data,nr)),
  BPF_JUMP(BPF_JMP|BPF_JGE|BPF_K,0x40000000u,0,1),
  BPF_STMT(BPF_RET|BPF_K,SECCOMP_RET_KILL_PROCESS),
  BPF_JUMP(BPF_JMP|BPF_JEQ|BPF_K,SYS_socket,3,0),
  BPF_JUMP(BPF_JMP|BPF_JEQ|BPF_K,SYS_socketpair,static_cast<unsigned char>(allowPrivateSocketpair?3:2),0),
  BPF_JUMP(BPF_JMP|BPF_JEQ|BPF_K,SYS_io_uring_setup,1,0),
  BPF_STMT(BPF_RET|BPF_K,SECCOMP_RET_ALLOW),
  BPF_STMT(BPF_RET|BPF_K,SECCOMP_RET_ERRNO|EPERM),
  BPF_STMT(BPF_LD|BPF_W|BPF_ABS,offsetof(seccomp_data,args[0])),
  BPF_JUMP(BPF_JMP|BPF_JEQ|BPF_K,AF_UNIX,0,1),
  BPF_STMT(BPF_RET|BPF_K,SECCOMP_RET_ALLOW),
  BPF_STMT(BPF_RET|BPF_K,SECCOMP_RET_ERRNO|EPERM)
 };
 sock_fprog prog{static_cast<unsigned short>(sizeof(code)/sizeof(code[0])),code};
 return !prctl(PR_SET_NO_NEW_PRIVS,1,0,0,0)&&!prctl(PR_SET_SECCOMP,SECCOMP_MODE_FILTER,&prog);
#else
 return false;
#endif
}
}
