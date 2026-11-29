// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <ctime>
#include <filesystem>
#include <string>
#include <string_view>
namespace syspulse::native {
struct UpdateCheck { bool authenticated{},newer{}; std::string version,reason,token,filename,digest; std::size_t bytes{}; std::string previousFilename,previousDigest; std::size_t previousBytes{}; };
// Only the exact signed package bound to the reviewed token is eligible.
bool nativePayloadMatches(const UpdateCheck&,const std::filesystem::path&);
bool nativeUpdatePlanMatches(std::string_view output,std::string_view version);
UpdateCheck discoverNativeUpdate();
int installNativeUpdate(std::string_view token);
// Verification of discovery metadata only. Never installs or invokes elevation.
UpdateCheck verifyNativeSnapshot(const std::filesystem::path& key,const std::filesystem::path& inrelease,const std::filesystem::path& packages,const std::string& installed,std::time_t now);
std::string checkNativeUpdate();
}
