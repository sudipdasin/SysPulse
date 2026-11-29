// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "syspulse/native/admin_request.hpp"
#include <memory>
namespace syspulse::native {
std::optional<AdminRequest> adminRequestFor(const Command&);
// Owns a private inherited socket, not a listening service or saved credential.
class AdminSession {
    int fd_=-1, pid_=-1;
    AdminLifecycle lifecycle_;
    void disconnect() noexcept;
public:
    AdminSession()=default; ~AdminSession();
    AdminSession(const AdminSession&)=delete; AdminSession& operator=(const AdminSession&)=delete;
    Result execute(const AdminRequest&);
    bool lock() noexcept;
    bool ready()const noexcept{return lifecycle_.state()==AdminLifecycle::State::Ready;}
    bool connected()const noexcept;
    bool uncertain()const noexcept{return lifecycle_.state()==AdminLifecycle::State::Uncertain;}
};
// Shared bounded framing used by both endpoints. Timeout is for authentication only.
bool adminSend(int fd,std::string_view bytes);
bool adminReadLine(int fd,std::string& line,std::size_t limit,int timeoutMs=-1);
bool adminReadExact(int fd,std::string& bytes,std::size_t count);
bool adminSendResult(int fd,const Result&);
std::optional<Result> adminReceiveResult(int fd);
bool adminTrustedExecutable(const std::string& path);
}
