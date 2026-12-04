// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <optional>
#include <string>
#include <string_view>
namespace syspulse::native {
struct LegacyPreferences { std::optional<bool> artwork, automaticSignedCheck; std::string channel; };
std::optional<LegacyPreferences> parseLegacyPreferences(std::string_view bytes);
std::optional<LegacyPreferences> readLegacyPreferences();
bool importLegacyArtwork(bool reviewed);
}
