// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <functional>
#include <iosfwd>
#include <string>
#include <string_view>
namespace syspulse::native {
enum class CloudBackupAction { CreateKey, Seal, Restore, Verify };
// Explicitly selected regular file; no network or root.
int runCloudBackup(CloudBackupAction, const std::string& source, const std::string& key,
                   const std::string& destination, std::istream&, std::ostream&,
                   const std::function<bool()>& cancelled={});
int runCloudDelta(bool create,const std::string& base,const std::string& other,const std::string& key,const std::string& destination,std::istream&,std::ostream&,const std::function<bool()>& cancelled={});
int runCloudTree(bool seal,const std::string& source,const std::string& key,const std::string& destination,std::istream&,std::ostream&,const std::function<bool()>& cancelled={});
int createCloudLocalProfile(const std::string& path,const std::string& source,const std::string& key,const std::string& workspace,const std::string& hours,std::istream&,std::ostream&);
int runCloudLocalProfile(const std::string& path,std::ostream&,const std::function<bool()>& cancelled={},const std::string& expectedProfile={});
int setCloudLocalPause(const std::string& path,bool pause,std::istream&,std::ostream&);
int exportCloudLocalTimer(const std::string& path,const std::string& dest,std::istream&,std::ostream&);
int restoreCloudLocalProfile(const std::string& path,const std::string& dest,std::istream&,std::ostream&,const std::function<bool()>& cancelled={});
int enrollCloudSchedule(const std::string& profile,const std::string& config,const std::string& remote,std::istream&,std::ostream&,const std::function<bool()>& cancelled={});
int revokeCloudSchedule(const std::string& profile,std::istream&,std::ostream&);
int runCloudSchedule(const std::string& profile,std::ostream&,const std::function<bool()>& cancelled={},const std::string& expectedProfile={},const std::string& expectedGrant={});
int verifyCloudSchedule(const std::string& profile,std::istream&,std::ostream&,const std::function<bool()>& cancelled={});
int exportCloudScheduleTimer(const std::string& profile,const std::string& dest,std::istream&,std::ostream&);
bool validCloudRemote(std::string_view remote);
bool validCloudAdapterAction(std::string_view action);
int manageCloudAdapter(const std::string&,std::istream&,std::ostream&,const std::function<bool()>& cancelled={});
bool validManagedProvider(std::string_view provider);
std::string managedCloudConfig(const std::string& remote);
std::string managedCloudSeed(const std::string& password);
int runManagedCloudProbe(const std::string& config,const std::string& remote,const std::string& workspace,std::ostream&,const std::function<bool()>& cancelled={});
int enrollManagedCloud(const std::string& provider,std::istream&,std::ostream&,const std::function<bool()>& cancelled={});
std::string cloudBackupReadiness();
// Account must already be configured in an encrypted rclone config. First-wave providers only.
// Upload creates a new opaque object and compares independent remote bytes; fetch requires pinned digest.
int runCloudAccountCheck(const std::string& config,const std::string& remote,std::istream&,std::ostream&,const std::function<bool()>& cancelled={});
int runCloudTransfer(bool upload,const std::string& file,const std::string& key,
                     const std::string& config,const std::string& remote,const std::string& expected,
                     std::istream&,std::ostream&,const std::function<bool()>& cancelled={});
bool cloudRemoteListing(std::string_view listing,std::string_view alias);
bool cloudRemoteProvider(std::string_view json,std::string_view alias);

// Experimental direct Dropbox desktop OAuth; no rclone configuration or embedded client secret.
int reauthorizeDropboxOAuth(const std::string&,std::istream&,std::ostream&,const std::function<bool()>& cancelled={});
int disconnectDropboxOAuth(const std::string&,std::istream&,std::ostream&,const std::function<bool()>& cancelled={});
int enrollDropboxOAuth(const std::string& client,std::istream&,std::ostream&,const std::function<bool()>& cancelled={});
int runDropboxDeltaTransfer(bool upload,const std::string& profile,const std::string& base,const std::string& file,const std::string& key,const std::string& expected,std::istream&,std::ostream&,const std::function<bool()>& cancelled={});
int runDropboxOAuthTransfer(bool upload,const std::string& profile,const std::string& file,const std::string& key,const std::string& expected,std::istream&,std::ostream&,const std::function<bool()>& cancelled={});

int enrollDropboxSchedule(const std::string&,const std::string&,std::istream&,std::ostream&,const std::function<bool()>& cancelled={});
int revokeDropboxSchedule(const std::string&,std::istream&,std::ostream&);
int runDropboxSchedule(const std::string&,std::ostream&,const std::function<bool()>&,const std::string&,const std::string&);
int restoreDropboxSchedule(const std::string&,const std::string&,const std::string&,std::istream&,std::ostream&,const std::function<bool()>& cancelled={});
int inspectDropboxSchedule(const std::string&,std::ostream&,const std::function<bool()>& cancelled={});
int verifyDropboxSchedule(const std::string&,std::istream&,std::ostream&,const std::function<bool()>& cancelled={},const std::string& selectedHash={});
int exportDropboxRecoveryTicket(const std::string&,const std::string&,const std::string&,std::istream&,std::ostream&,const std::function<bool()>& cancelled={});
int recoverDropboxTicket(const std::string&,const std::string&,const std::string&,const std::string&,std::istream&,std::ostream&,const std::function<bool()>& cancelled={});
int exportDropboxScheduleTimer(const std::string&,const std::string&,std::istream&,std::ostream&);
}
