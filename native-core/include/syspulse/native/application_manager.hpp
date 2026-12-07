// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <optional>
#include <string>
#include <string_view>
namespace syspulse::native {
bool validApplicationPackage(std::string_view name);
// Canonical single-target APT plan; reject dependency cascades and other actions.
std::optional<std::string> selfRemovalToken(std::string_view mode,std::string_view state,std::string_view simulation);
std::optional<std::string> currentSelfRemovalToken(std::string_view mode);
std::string applicationInventory();
std::string applicationReview(std::string_view name);
std::string applicationDependencyReview();
std::string selfApplicationLeftovers();
int applySelfRemoval(std::string_view mode,std::string_view token);
}
