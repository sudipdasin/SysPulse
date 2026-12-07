// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>
#include <string_view>
namespace syspulse::native {
// Local presentation only. Never authorizes operations or shares evidence.
std::string refinedDiagnosisOverview(std::string_view evidence);
std::string boundedDiagnosisReport(std::string_view evidence,bool receiptBounded);
}
