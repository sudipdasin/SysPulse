// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>
namespace syspulse::native {
struct TuningCandidates { std::array<std::set<unsigned>,8> values; bool partial{}; unsigned files{}; };
void inspectTuningConfig(TuningCandidates&,std::string_view);
std::string tuningConflictReport(const TuningCandidates&,const std::array<std::optional<unsigned>,8>&);
struct PackageAuditRow { std::string name,version,architecture; bool held{}; };
std::vector<PackageAuditRow> selectedPackageAudit(std::string_view);
struct UsbPowerEvidence {unsigned devices{},forcedOn{},automatic{},active{},suspended{},unknownPolicy{},unknownRuntime{};bool partial{};};
void observeUsbPower(UsbPowerEvidence&,std::string_view policy,std::string_view runtime);
std::string usbPowerEvidenceReport(const UsbPowerEvidence&);
std::string liveUsbPowerReport();
std::string failedUnitDetails(std::string_view);
std::string sourceDerivedAudit();
}
