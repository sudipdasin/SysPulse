// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <optional>
#include <string_view>
namespace syspulse::native {
enum class AppearanceTheme { System, Light, Dark };
struct Appearance { AppearanceTheme theme=AppearanceTheme::System; bool artwork=true; };
std::optional<Appearance> parseAppearance(std::string_view);
Appearance loadAppearance();
// Shared lock for native preference writers; caller closes returned fd.
int lockPreferenceWrites(int homeFd);
bool saveAppearance(Appearance);
}
