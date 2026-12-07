// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <optional>
#include <string>
#include <vector>
namespace syspulse::native {
// Only called by typed local Restic and regular-file recovery adapters; existing private workspace required.
std::optional<std::string> captureTechnologyLocal(std::vector<std::string>,const std::string& workspace);
// Internal only: fixed callers in technology_qualification.cpp, never user argv.
std::optional<std::string> captureTechnologyFixture(std::vector<std::string>,const std::string& workspace);
}
