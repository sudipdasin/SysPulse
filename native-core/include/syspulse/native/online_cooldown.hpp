// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <optional>
namespace syspulse::native {
struct OnlineAttempt { unsigned tier; std::uint64_t stamp; };
std::optional<OnlineAttempt> beginOnlineAttempt(unsigned tier);
bool finishOnlineAttempt(OnlineAttempt attempt,bool success);
bool reserveOnlineCooldown(unsigned tier);
namespace detail {
std::optional<OnlineAttempt> beginOnlineAttemptAt(int directory,unsigned tier,std::uint64_t nowNs);
bool finishOnlineAttemptAt(int directory,OnlineAttempt attempt,bool success);
bool reserveOnlineCooldownAt(int directory,unsigned tier,std::uint64_t nowNs);
}
}
