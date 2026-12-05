// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <cstddef>
#include <iosfwd>
#include <functional>
#include <string>
namespace syspulse::native {
enum class RecoveryRoute { Initramfs, DriverIndexes, GrubRescue, OfflineImage, BootArtifact, BackupImage, RestoreImage, ApplyImageTransaction, RecoverImageTransaction, CloudKey, CloudSeal, CloudRestore, CloudVerify, CloudUpload, CloudFetch, CloudSealTree, CloudRestoreTree, CloudAccountCheck, CloudProfileCreate, CloudProfileRun, CloudProfilePause, CloudProfileResume, CloudProfileTimer, CloudProfileRestore, CloudScheduleEnroll, CloudScheduleRun, CloudScheduleRevoke, CloudScheduleTimer, CloudScheduleVerify, DropboxConnect, DropboxUpload, DropboxFetch, DropboxScheduleEnroll, DropboxScheduleRun, DropboxScheduleRevoke, DropboxScheduleTimer, DropboxScheduleVerify, DropboxReauthorize, DropboxDisconnect, DropboxScheduleStatus, DropboxHistoryVerify, DropboxHistoryRestore, DropboxRecoveryExport, DropboxRecoveryRestore, CloudDeltaCreate, CloudDeltaRestore, DropboxDeltaUpload, DropboxDeltaFetch, CloudManagedConnect, CloudAdapterMaintenance };
struct RecoveryForm {
    RecoveryRoute route{RecoveryRoute::Initramfs};
    std::array<std::string,7> values{};
    std::size_t selected{};
    void reset(RecoveryRoute next);
    std::size_t count() const;
    const char* label(std::size_t i) const;
    bool append(const std::string& text);
    void erase();
    bool valid() const;
};
int runRecoveryForm(const RecoveryForm&,std::istream&,std::ostream&,const std::function<bool()>& cancelled={});
}
