// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <optional>
#include <string>
namespace syspulse::native {
struct OnlineAttempt { unsigned tier; std::uint64_t stamp; std::uint64_t device; std::uint64_t inode; };
std::optional<OnlineAttempt> beginOnlineAttempt(unsigned tier,std::string* reason=nullptr);
bool finishOnlineAttempt(OnlineAttempt attempt,bool success);
// Only a typed shared gateway quota refusal can defer both hosted routes.
bool finishGatewayQuota(OnlineAttempt attempt);
// Upstream quota is route-specific, not a shared gateway budget refusal.
bool finishProviderQuota(OnlineAttempt attempt);
bool reserveOnlineCooldown(unsigned tier);
namespace detail {
std::optional<OnlineAttempt> beginOnlineAttemptAt(int directory,unsigned tier,std::uint64_t nowNs,std::string* reason=nullptr);
bool finishOnlineAttemptAt(int directory,OnlineAttempt attempt,bool success);
bool finishGatewayQuotaAt(int directory,OnlineAttempt attempt,std::uint64_t nowNs,std::int64_t utcSeconds);
bool finishProviderQuotaAt(int directory,OnlineAttempt attempt,std::uint64_t nowNs);
bool reserveOnlineCooldownAt(int directory,unsigned tier,std::uint64_t nowNs);
}
}
