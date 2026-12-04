// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <cstdint>
#include <string>
namespace syspulse::native {
enum class ExtSummaryState { unavailable, unsupported, consistent, mismatch };
struct ExtSummaryPlan {
    ExtSummaryState state{ExtSummaryState::unsupported};
    std::string detail;
    std::uint64_t oldBlocks{},newBlocks{},oldInodes{},newInodes{};
    // Exact bytes of the primary superblock before and after correction.
    std::array<unsigned char,1024> before{},after{};
};
// Read-only, restricted to fully initialized checksummed EXT metadata.
ExtSummaryPlan inspectExtSummary(int fd);
// ONLY for the independently preserved, disposable working copy. Revalidates
// evidence and exact bytes; never marks the filesystem clean or certified.
bool repairExtSummaryCopy(int fd,const ExtSummaryPlan& reviewed);
}
