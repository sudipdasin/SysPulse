// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "syspulse/native/health.hpp"
#include "syspulse/native/system_tools.hpp"
#include <string>
namespace syspulse::native {
struct TuningEvidence { std::optional<unsigned> swappiness,cachePressure; CompressionEvidence compression; };
std::optional<unsigned> parseTuningNumber(std::string_view,unsigned maximum);
std::string tuningReport(const HealthEvidence&,const PressureEvidence&,const TuningEvidence&);
TuningEvidence collectTuning();
// Structured output from util-linux; no serials, UUIDs, labels or mount paths.
std::string diskInventoryReport(std::string_view json,bool success,bool truncated);
struct BatteryEvidence {std::optional<unsigned> percent,healthPercent;std::string status;};
BatteryEvidence batteryEvidence(std::string_view capacity,std::string_view nowFull,std::string_view design,std::string_view status);
std::string powerReport();
}
