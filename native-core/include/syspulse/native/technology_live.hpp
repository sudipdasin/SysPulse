// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "syspulse/native/technology_operations.hpp"
namespace syspulse::native {
// Typed, local-only operations. A successful fixture never authorizes a physical disk write.
TechnologyOperationResult cleanerQuarantine(const std::vector<std::string>&);
TechnologyOperationResult technologyLive(const std::vector<std::string>&);
std::optional<std::string> structuredUdisks(std::string_view);
// Only complete bounded snapshot lists with unique full IDs; never expose metadata.
std::optional<std::vector<std::string>> resticSnapshotIds(std::string_view);
// Advisory single-snapshot restore size/count gate, not a filesystem quota.
bool resticRestoreSizeAdmitted(std::string_view);
// Advisory pinned-filesystem capacity with a fixed safety reserve; not a quota.
bool stagedWorkspaceCapacityAdmitted(const std::string&,std::uint64_t required);
// Direct staged member must belong to the workspace mount.
bool stagedWorkspaceMemberAdmitted(const std::string&,std::string_view,bool directory);
// Ordinary-user staged tree admission; no mount or mutation performed.
bool stagedRecoveryTreeAdmitted(const std::string&);
// Compare bounded staged tree names, types, modes and SHA256 payloads; not an immutable snapshot.
bool stagedRecoveryTreesEqual(const std::string&,const std::string&);
// Separate bounded repository inventory, not a disk quota or frozen tree.
bool stagedResticRepositoryAdmitted(const std::string&);
}
