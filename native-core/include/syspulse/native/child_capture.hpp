// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <optional>
#include <string>
#include <vector>
namespace syspulse::native {
// Internal transport. Callers must admit a trusted executable and typed arguments.
// The returned PID and read FD belong to the caller.
struct CapturedChild { int pid, fd; };
std::optional<CapturedChild> spawnCaptured(const std::string& executable,const std::vector<std::string>& arguments,bool nonblocking);
}
