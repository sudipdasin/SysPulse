// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <string_view>
namespace syspulse::native {
inline constexpr std::array<std::string_view,17> maintenanceToolPackages{{"restic","rsync","gddrescue","partclone","lynis","udisks2","smartmontools","lm-sensors","sysstat","rclone","timeshift","bleachbit","synaptic","nvme-cli","fwupd","atop","e2fsprogs"}};
constexpr bool maintenanceToolPackage(std::string_view name) noexcept {for(auto p:maintenanceToolPackages)if(name==p)return true;return false;}
constexpr std::string_view technologyInstallPackage(std::string_view id) noexcept {if(id=="ddrescue")return "gddrescue";if(id=="synaptic"||id=="gddrescue")return {};return maintenanceToolPackage(id)?id:std::string_view{};}
}
