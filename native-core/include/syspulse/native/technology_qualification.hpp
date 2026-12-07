// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "syspulse/native/technology_operations.hpp"
namespace syspulse::native {
// Explicit disposable-data test only. No user paths, devices, cloud or credentials.
std::vector<std::string> technologyQualificationPrerequisites(std::string_view id);
TechnologyOperationResult technologyQualification(std::string_view id);
// Advisory private history; never used to authorize a real operation.
std::string technologyQualificationHistory(std::string_view id);
}
