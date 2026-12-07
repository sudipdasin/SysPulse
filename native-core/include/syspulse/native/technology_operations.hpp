// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace syspulse::native {
struct RescueMapEvidence {
    std::uint64_t represented{}, rescued{}, untried{}, untrimmed{}, unscraped{}, bad{};
    std::size_t extents{};
};
// Strict bounded subset of GNU ddrescue mapfile format; not a disk identity proof.
std::optional<RescueMapEvidence> parseRescueMap(std::string_view);
struct TechnologyOperationResult { int status; std::string report; };
// Explicit local inputs, no block devices, deletion, installation, or restore.
TechnologyOperationResult technologyOperation(const std::vector<std::string>&);
}
