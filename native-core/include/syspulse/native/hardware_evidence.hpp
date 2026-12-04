// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
namespace syspulse::native {
struct ThermalEvidence {
    std::optional<int> hottestMilliC, controlMilliC;
    unsigned readings{}, withLimits{}, warning{}, critical{};
    bool incomplete{};
};
std::optional<int> parseMilliC(std::string_view);
ThermalEvidence collectThermalEvidence(const std::filesystem::path& root="/sys/class/hwmon");
std::string thermalEvidenceReport(const ThermalEvidence&);
}
