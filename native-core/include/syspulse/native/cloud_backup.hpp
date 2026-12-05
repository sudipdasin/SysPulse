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
int runCloudTree(bool seal,const std::string& source,const std::string& key,const std::string& destination,std::istream&,std::ostream&,const std::function<bool()>& cancelled={});
int createCloudLocalProfile(const std::string& path,const std::string& source,const std::string& key,const std::string& workspace,const std::string& hours,std::istream&,std::ostream&);
int runCloudLocalProfile(const std::string& path,std::ostream&,const std::function<bool()>& cancelled={});
bool validCloudRemote(std::string_view remote);
std::string cloudBackupReadiness();
// Account must already be configured in an encrypted rclone config. First-wave providers only.
// Upload creates a new opaque object and compares independent remote bytes; fetch requires pinned digest.
int runCloudAccountCheck(const std::string& config,const std::string& remote,std::istream&,std::ostream&,const std::function<bool()>& cancelled={});
int runCloudTransfer(bool upload,const std::string& file,const std::string& key,
                     const std::string& config,const std::string& remote,const std::string& expected,
                     std::istream&,std::ostream&,const std::function<bool()>& cancelled={});
bool cloudRemoteListing(std::string_view listing,std::string_view alias);
bool cloudRemoteProvider(std::string_view json,std::string_view alias);

}
