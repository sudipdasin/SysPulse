// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <vector>
namespace syspulse::native {
// Read-only kernel topology resolver. Distinct kernel disks are not proof of
// physically independent hardware (e.g. hypervisor storage or SAN aliases).
using DiskLeaves=std::set<std::string>;
std::optional<DiskLeaves> backupDiskLeaves(const std::filesystem::path& sysRoot,const std::string& device);
bool separateBackupDisks(const std::filesystem::path& sysRoot,const std::string& backup,const std::vector<std::string>& protectedDevices);
}
