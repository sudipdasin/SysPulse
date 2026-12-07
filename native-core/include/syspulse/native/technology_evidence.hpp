// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "syspulse/native/technology_operations.hpp"
namespace syspulse::native {
// Independent bounded local evidence; no external utilities, privilege or mutation.
TechnologyOperationResult technologyEvidence(const std::vector<std::string>& args);
}
