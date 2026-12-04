// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>
#include <string_view>
namespace syspulse::native {
struct MountHealth {bool available{},partial{},rootSeen{},rootReadOnly{};unsigned rows{},invalid{},loops{},extFamily{},exfat{},ntfs{},readOnlyData{},loopExt{},loopReadOnly{};};
// Mount metadata only; never exposes paths, devices, share names or credentials.
MountHealth parseMountHealth(std::string_view);
MountHealth collectMountHealth();
std::string mountHealthReport(const MountHealth&);
}
