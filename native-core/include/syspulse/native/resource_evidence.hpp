// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "syspulse/native/runtime.hpp"
#include <string>
namespace syspulse::native {
struct ZramStats { std::uint64_t original{}, compressed{}, allocated{}; };
std::optional<ZramStats> parseZramStats(std::string_view);
struct SwapInventory { unsigned zram{}, other{}; };
std::optional<SwapInventory> parseSwapInventory(std::string_view);
struct MemoryLimit { bool unlimited{}; std::uint64_t bytes{}; };
std::optional<MemoryLimit> parseMemoryLimit(std::string_view);
struct HierarchyLimit { std::optional<std::uint64_t> tightest; bool complete{}; };
HierarchyLimit summarizeHierarchy(const std::vector<std::optional<MemoryLimit>>&);
struct MemoryEvents { std::uint64_t high{},max{},oom{},kills{}; };
std::optional<MemoryEvents> parseMemoryEvents(std::string_view);
std::optional<std::string> parseUnifiedCgroup(std::string_view);
struct ResourceEvidence {
    std::optional<SwapInventory> swaps;
    std::optional<ZramStats> zram;
    unsigned zramReadable{};
    bool zramPartial{};
    std::optional<std::uint64_t> groupCurrent;
    std::optional<MemoryLimit> groupMax,groupHigh;
    std::optional<MemoryEvents> groupEvents;
    HierarchyLimit visibleMax,visibleHigh;
};
ResourceEvidence collectResourceEvidence();
std::string resourceEvidenceReport(const PressureEvidence&,const ResourceEvidence&);
}
