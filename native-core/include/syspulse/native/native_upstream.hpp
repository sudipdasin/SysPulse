// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "syspulse/native/technology_operations.hpp"
namespace syspulse::native {
TechnologyOperationResult filesystemSignature(const std::string& path);
TechnologyOperationResult journalSummary();
}
