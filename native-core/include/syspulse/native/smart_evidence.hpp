// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>
#include <string_view>
namespace syspulse::native {
// Offline smartctl JSON only. The supplied exit code must match the tool's
// embedded exit status before a passing result can be reported. No device access.
std::string smartEvidenceJson(std::string_view input,unsigned exitCode,bool bounded=false);
}
