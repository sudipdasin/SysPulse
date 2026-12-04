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
    Result execute(const AdminRequest&,bool allowAuthenticate=true);
    bool lock() noexcept;
    bool ready()const noexcept{return lifecycle_.state()==AdminLifecycle::State::Ready;}
    bool connected()const noexcept;
    bool uncertain()const noexcept{return lifecycle_.state()==AdminLifecycle::State::Uncertain;}
};
// Shared bounded framing used by both endpoints. A deadline covers the entire frame;
// timeout never establishes that an in-flight action did not occur.
bool adminSend(int fd,std::string_view bytes,int timeoutMs=30000);
bool adminReadLine(int fd,std::string& line,std::size_t limit,int timeoutMs=30000);
bool adminReadExact(int fd,std::string& bytes,std::size_t count,int timeoutMs=30000);
bool adminSendResult(int fd,const Result&,int timeoutMs=30000);
std::optional<Result> adminReceiveResult(int fd,int timeoutMs=900000);
bool adminTrustedExecutable(const std::string& path);
}
