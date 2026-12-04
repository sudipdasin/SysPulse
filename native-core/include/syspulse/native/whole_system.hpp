// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <iosfwd>
namespace syspulse::native {
struct InputInventory {unsigned keyboards{},pointers{},events{};bool partial{};};
InputInventory parseInputInventory(std::string_view);
struct SystemCoverageEvidence {
    bool storageHold{},storageKnown{};
    std::optional<unsigned> disks, inputKeyboards,inputPointers, graphics,audio, batteries, usb, network;
    std::optional<bool> rootSpaceLow,rootInodesLow,rootReadOnly,storageIo,filesystemFault,diskHealthFault,oom,networkCounters,bootTiming, failedSystemUnits,failedUserUnits,packageProblems, memoryPressure, thermalWarning, graphicsError, networkError, kernelError, authError, appCrash;
};
std::string systemCoverageReport(const SystemCoverageEvidence&);
std::string wholeSystemCoverage();
// PCI class is a 24-bit hex value from sysfs. Only stable coarse categories
// are exported; no device paths, vendor IDs, or serials are sent to an advisor.
std::optional<unsigned> repairDriverClass(std::string_view raw);
// Only native, reviewed setting trials. Model text is never an argument.
int runGuardedDesktopRepair(std::string_view symptom,std::istream&,std::ostream&);
struct GuardedTrialServices {
    std::function<bool()> storageSafe;
    std::function<bool()> applyVerifiedDurable;
    std::function<bool()> restoreExact;
    std::function<bool()> retainExact;
};
int runGuardedTrial(std::istream&,std::ostream&,const GuardedTrialServices&);
}
