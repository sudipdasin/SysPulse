// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <iosfwd>
#include <string>
#include <string_view>
#include <set>
#include <optional>
namespace syspulse::native {
bool validInitramfsListing(std::string_view listing, std::string_view release);
bool validModuleDependencies(std::string_view,const std::set<std::string>&);
int rebuildDriverIndexes(const std::string&,const std::string&,std::istream&,std::ostream&);
std::optional<std::string> grubRescueConfig(std::string_view release,std::string_view bootUuid,std::string_view rootUuid,std::string_view layout);
bool validX64EfiApplication(std::string_view bytes);
bool validX86KernelHeader(std::string_view bytes,std::string_view release);
int buildGrubRescueBundle(const std::string& release,const std::string& workspace,const std::string& bootUuid,const std::string& rootUuid,const std::string& layout,const std::string& kernelHash,const std::string& initramfsHash,std::istream&,std::ostream&);
int rebuildInitramfs(const std::string& release,const std::string& workspace,std::istream&,std::ostream&);
}
