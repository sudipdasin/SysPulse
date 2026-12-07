// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <iosfwd>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace syspulse::native {
struct RecoveryMount { std::string device, target, type; bool readOnly{},superReadOnly{}; };
struct RecoveryInventory { std::vector<RecoveryMount> mounts; bool complete{}; };
struct ExtFault { std::string device,target,backing,hostType; std::optional<std::uint64_t> errors,first,last; bool readOnly{}; };
struct StorageRecoveryEvidence { bool complete{}; std::vector<ExtFault> filesystems; bool readOnlyCritical{}; };
RecoveryInventory parseRecoveryMounts(std::string_view);
std::optional<std::uint64_t> storageCounter(std::string_view);
StorageRecoveryEvidence collectStorageRecovery();
bool criticalReadOnlyMount(const RecoveryInventory&);
bool storageMutationHold(const StorageRecoveryEvidence&);
bool storagePersistentHold();
bool storagePersistentHoldFor(unsigned uid);
bool storageMaintenanceHold();
int clearStorageHold(std::istream&,std::ostream&);
std::string storageRecoveryReport(const StorageRecoveryEvidence&,bool localDetails=false);
std::string storageRecoveryDelta(const StorageRecoveryEvidence&,const StorageRecoveryEvidence&);
std::string storageRecoveryPreflight();
int recoverImageCopy(const std::string& source,const std::string& destination,std::istream&,std::ostream&);
}
