// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/child_capture.hpp"
#if defined(__linux__)
#include <fcntl.h>
#include <spawn.h>
#include <unistd.h>
extern char** environ;
#endif
namespace syspulse::native {
std::optional<CapturedChild> spawnCaptured(const std::string& executable,const std::vector<std::string>& arguments,bool nonblocking){
#if defined(__linux__)
    if(executable.empty()||executable.front()!='/'||executable.find('\0')!=executable.npos)return {};
    std::vector<char*> argv{const_cast<char*>(executable.c_str())};
    for(const auto& argument:arguments){if(argument.find('\0')!=argument.npos)return {};argv.push_back(const_cast<char*>(argument.c_str()));}
    argv.push_back(nullptr);
    // Construct the environment before spawning; retain desktop session env.
    std::vector<std::string> environment;
    for(auto p=environ;p&&*p;++p){std::string entry(*p);if(entry.rfind("LC_ALL=",0)!=0&&entry.rfind("SYSTEMD_COLORS=",0)!=0)environment.push_back(std::move(entry));}
    environment.emplace_back("LC_ALL=C");environment.emplace_back("SYSTEMD_COLORS=0");
    std::vector<char*> env;for(auto& entry:environment)env.push_back(entry.data());env.push_back(nullptr);
    int pipe[2];if(pipe2(pipe,O_CLOEXEC))return {};
    // Standard descriptors may be closed on entry. Move both ends above 2.
    int readFd=fcntl(pipe[0],F_DUPFD_CLOEXEC,3),writeFd=fcntl(pipe[1],F_DUPFD_CLOEXEC,3);
    close(pipe[0]);close(pipe[1]);
    if(readFd<0||writeFd<0){if(readFd>=0)close(readFd);if(writeFd>=0)close(writeFd);return {};}
    if(nonblocking){const int flags=fcntl(readFd,F_GETFL);if(flags<0||fcntl(readFd,F_SETFL,flags|O_NONBLOCK)){close(readFd);close(writeFd);return {};}}
    posix_spawn_file_actions_t actions;int rc=posix_spawn_file_actions_init(&actions);const bool initialized=rc==0;
    if(!rc)rc=posix_spawn_file_actions_addopen(&actions,0,"/dev/null",O_RDONLY,0);
    if(!rc)rc=posix_spawn_file_actions_adddup2(&actions,writeFd,1);
    if(!rc)rc=posix_spawn_file_actions_adddup2(&actions,writeFd,2);
    if(!rc)rc=posix_spawn_file_actions_addclosefrom_np(&actions,3);
    pid_t pid=-1;if(!rc)rc=posix_spawn(&pid,executable.c_str(),&actions,nullptr,argv.data(),env.data());
    if(initialized)posix_spawn_file_actions_destroy(&actions);
    close(writeFd);if(rc){close(readFd);return {};}
    return CapturedChild{static_cast<int>(pid),readFd};
#else
    (void)executable;(void)arguments;(void)nonblocking;return {};
#endif
}
}
