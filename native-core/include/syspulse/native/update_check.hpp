// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <ctime>
#include <sys/types.h>
#include <filesystem>
#include <string>
#include <string_view>
namespace syspulse::native {
struct UpdateCheck { bool authenticated{},newer{}; std::string version,reason,token,filename,digest; std::size_t bytes{}; std::string previousFilename,previousDigest; std::size_t previousBytes{}; std::time_t issued{}; std::string releaseDigest{}; };
// Only the exact signed package bound to the reviewed token is eligible.
bool nativePayloadMatches(const UpdateCheck&,const std::filesystem::path&);
bool nativeRetainedUpdateMatches(const UpdateCheck& reviewed,const std::filesystem::path& key,const std::filesystem::path& inrelease,const std::filesystem::path& packages,const std::filesystem::path& previous,const std::filesystem::path& candidate,const std::string& installed,std::time_t at);
bool nativeCandidateLayout(const std::filesystem::path&);
bool nativeRecoveryMatches(const std::filesystem::path&,const std::filesystem::path&);
bool nativeUpdatePlanMatches(std::string_view output,std::string_view version,bool downgrade=false,std::string_view previous={});
// Exact supported preview payload and package-manager advisory lock inspection.
bool nativeFullPayloadMatches(const std::filesystem::path& installedRoot,const std::filesystem::path& expectedRoot);
bool nativeFullPayloadMatches(const std::filesystem::path& installedRoot,const std::filesystem::path& expectedRoot,uid_t installedOwner);
int verifyInstalledRecoveryArtifact(const std::filesystem::path& deb,const std::string& expected,const std::string& expectedDigest);
bool nativePackageLockFree(const std::filesystem::path&,uid_t);
UpdateCheck discoverNativeUpdate();
int installNativeUpdate(std::string_view token);
int nativeRecoveryStatus();
int recoverNativeUpdate(std::string_view token);
int reconcileNativeUpdate(std::string_view token);
// Verification of discovery metadata only. Never installs or invokes elevation.
UpdateCheck verifyNativeSnapshot(const std::filesystem::path& key,const std::filesystem::path& inrelease,const std::filesystem::path& packages,const std::string& installed,std::time_t now);
// Read-only initial admission: no update token and no privileged broker route.
UpdateCheck verifyNativeBootstrapSnapshot(const std::filesystem::path& key,const std::filesystem::path& inrelease,const std::filesystem::path& packages,const std::string& expected,std::time_t now);
// Offline pre-signing admission only; a supplied digest is not authentication.
int verifyNativePackageArtifact(const std::filesystem::path& deb,const std::string& expected,const std::string& expectedDigest);
int verifyLegacyBootstrap(const std::filesystem::path& snapshot,const std::filesystem::path& deb,const std::string& expected,const std::string& expectedDigest);
std::string checkNativeUpdate();
}
