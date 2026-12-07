// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace syspulse::native {
struct CleanerRuleReview { std::string id; std::vector<std::string> paths; };
// Strict, deliberately incomplete CleanerML subset. Never executes actions.
bool cleanerRuleReviewAvailable() noexcept;
std::optional<CleanerRuleReview> reviewCleanerRule(std::string_view bytes);
std::string cleanerRuleReviewReport(const CleanerRuleReview&);
// Read-only exact-file preview under an explicitly pinned home directory.
std::optional<std::string> cleanerRulePreview(std::string_view xml,const std::string& home,bool fingerprints=false);
std::optional<std::string> cleanerAccountHome();
}
