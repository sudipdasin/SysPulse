// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <optional>
#include <iosfwd>
#include <string>
#include <string_view>
namespace syspulse::native {
enum class RecoveryArtifact { Unknown, Missing, Present, Invalid };
struct BootRecoveryEvidence {RecoveryArtifact kernel{},initrd{},modules{},grub{};};
bool validKernelRelease(std::string_view);
std::string bootRecoveryReport(const BootRecoveryEvidence&);
std::optional<unsigned> ipv4DefaultRoutes(std::string_view);
std::string recoveryEvidenceReport();
int stageBootArtifact(const std::string& source,const std::string& staging,const std::string& kind,const std::string& release,const std::string& sha256,std::istream&,std::ostream&);
}
