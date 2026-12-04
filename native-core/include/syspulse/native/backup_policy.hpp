// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "syspulse/native/maintenance.hpp"
#include <functional>
#include <iosfwd>
#include <optional>
#include <string_view>
namespace syspulse::native {
// Critical persistent OS modifications require a newly created system restore point.
constexpr bool requiresSystemSnapshot(Operation op) noexcept {
 switch(op){case Operation::ConfigurePackages:case Operation::ApplyUpgrade:case Operation::ApplyRepair:case Operation::ApplyAutonomousPackageRepair:case Operation::InstallNativeUpdate:case Operation::TrimTimerEnable:case Operation::TrimTimerDisable:case Operation::TrimRoot:return true;default:return false;}
}
std::optional<std::string> approvedSnapshotConfig(std::string_view json);
std::optional<std::string> listedSnapshot(std::string_view listing,std::string_view comment);
using SnapshotRunner=std::function<Result(const std::vector<std::string>&)>;
// Pure orchestration contract; production uses only the trusted distro executable.
std::optional<std::string> createReviewedSnapshot(std::string_view uuid,std::string_view nonce,const SnapshotRunner& run);
struct SystemSnapshotGuard {
 int lockFd=-1; std::string receipt;
 private:
 int ledgerFd_=-1; std::string token_; bool begun_=false;
 public:
 SystemSnapshotGuard()=default; ~SystemSnapshotGuard();
 SystemSnapshotGuard(const SystemSnapshotGuard&)=delete;SystemSnapshotGuard& operator=(const SystemSnapshotGuard&)=delete;
 bool create(std::string_view purpose="manual");
 bool beginMutation();
 bool finishMutation(bool commandCompleted);
};
bool persistSnapshotReceiptAt(int directoryFd,std::string_view uuid,std::string_view snapshot,std::string_view nonce,std::string_view purpose);
int runAppPreferenceRestore(const std::string& snapshot,bool scale,std::istream&,std::ostream&);
int runSystemSnapshot(std::istream&,std::ostream&);
int runSystemBackupReadiness(std::ostream&);
// An absent active marker is clear; an invalid or unreadable marker is a hold.
enum class CriticalHoldState { Clear, Pending, Unsafe };
struct CriticalHold { CriticalHoldState state=CriticalHoldState::Unsafe; std::string token, snapshotReceipt; };
CriticalHold criticalHoldAt(int directoryFd);
bool beginCriticalHoldAt(int directoryFd,std::string_view token);
bool closeCriticalHoldAt(int directoryFd,std::string_view token,bool reviewed);
// Independent package evidence is required before completing package holds.
// The callbacks are fixed trusted commands in production; fixtures can test refusal.
bool verifyPackageRecovery(const SnapshotRunner& run,const std::function<bool()>& stable);
bool verifyCriticalRecovery(const CriticalHold&,const SnapshotRunner& snapshotRun,
                            const std::function<bool(std::string_view)>& mediaReady,
                            const std::function<bool()>& packageReady);
int runPackageRecoveryHealth(std::ostream&);
int runCriticalRecoveryStatus(std::ostream&);
int runCriticalRecoveryReview(std::string_view token,std::istream&,std::ostream&);
// Copy-only data and application backup. Restore always publishes to a new directory.
int runDirectoryBackup(const std::string& source,const std::string& workspace,bool restore,std::istream&,std::ostream&);
bool backupApplicationState(std::string& receipt);
}
