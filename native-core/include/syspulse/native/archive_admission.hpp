// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <filesystem>
#include <map>
#include <string_view>
#include <cstddef>
#include <optional>
#include <vector>
#include <string>
namespace syspulse::native {
struct ArchiveMember { bool directory; unsigned mode; std::size_t maxBytes; bool required{true}; };
using ArchiveLayout=std::map<std::string,ArchiveMember>;
// Strict canonical tar subset produced by the reviewed Debian packaging tool.
bool validateNativeTar(std::string_view tar,const ArchiveLayout& expected,std::size_t limit);
// Decompression only: no extraction. Bounded child group, address space, CPU, time and bytes.
bool preflightNativeTar(const std::filesystem::path&,bool control,const ArchiveLayout&);
// Internal read-only update inspection only; never package mutation.
std::optional<std::string> captureUpdateInspection(std::vector<std::string>,unsigned seconds);
// Exact curl write-out frame; reject redirects and every non-200 status.
std::optional<std::string> admitOnlineHttp200(std::string_view output,std::size_t bodyLimit);
// Exact fixed gateway quota frame; never treated as model evidence.
bool isGatewayQuotaFrame(std::string_view output);
bool isProviderQuotaFrame(std::string_view output);
bool cloudGatewayConfigured() noexcept;
// Optional administrator-provisioned llama.cpp model. No downloads or network.
std::string localModelReadiness();
std::optional<std::string> captureLocalPriorityReview(std::string_view prompt);
// Internal fixed read-only diagnostic routes.
std::optional<std::string> captureDiagnosticInspection(std::vector<std::string>,bool session=false);
bool capturePointerSettingWrite(unsigned slot,int value);
bool captureAudioServiceStart(unsigned slot);
bool captureKeyboardSettingWrite(unsigned slot,bool value);
bool captureThemeSettingWrite(const std::string& name);
std::optional<std::string> capturePublicIssueResearch(unsigned source,unsigned iid=0);
std::string_view officialResearchUrl(unsigned category);
std::optional<std::string> captureOfficialResearch(unsigned category);
std::optional<std::string> captureCommunityResearch(unsigned category);
std::optional<std::string> captureCommunityAnswer(unsigned id);
std::optional<std::string> captureHostedAdvisory(unsigned tier,std::string_view model,std::string_view report,std::string_view publicSources);
std::optional<std::string> captureAnonymousModels();
// Per-worker status contains fixed categories and numeric protocol codes only.
std::string onlineAttemptDiagnostic();
// Fixed build-time route; empty until the dedicated gateway is qualified.
std::optional<std::string> captureSynthesis(std::string_view request);
}
