// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <functional>
#include <iosfwd>
#include <string>
namespace syspulse::native {
// Read-only capture of an exclusively opened, offline, kernel-read-only physical
// block device to an independently backed private root-owned directory.
// Capture does not write to the source device.
int runBlockCapture(const std::string& source,const std::string& destination,std::istream&,std::ostream&);
// Offline restore review only: physical writes remain disabled pending hardware qualification.
// Ordinary-user, private regular-image workspace only; never a physical disk.
int runPrivateImageTransaction(const std::string& workspace,const std::string& source,const std::string& target,const std::string& preimage,const std::string& expected,std::istream&,std::ostream&,const std::function<bool()>& cancelled={});
int runPrivateImageRecovery(const std::string& workspace,const std::string& target,const std::string& preimage,const std::string& sourceSha,const std::string& preimageSha,const std::string& observedSha,std::istream&,std::ostream&,const std::function<bool()>& cancelled={});
int runBlockRestoreReadiness(const std::string& image,const std::string& target,const std::string& preimage,const std::string& expected,std::ostream&);
namespace detail {
// Internal streaming primitive; caller must pin and validate source and directory.
// Used by production block capture and real regular-file I/O fixtures.
struct BlockCaptureResult { bool published{},durable{}; std::string sha256; };
BlockCaptureResult captureVerifiedFd(int input,int directory,const std::string& leaf,std::uint64_t bytes,const std::function<bool()>& revalidate);
// Real destructive streaming transaction for disposable regular-file lab fixtures.
// No public physical-device write route until real rescue-media qualification.
struct BlockRestoreResult { bool intentDurable{},writeStarted{},verified{},complete{}; std::string preimageSha256; };
BlockRestoreResult restoreVerifiedImageFd(int image,int target,int directory,const std::string& leaf,std::uint64_t bytes,const std::string& expected,const std::function<bool()>& revalidate);
// Explicit rollback of a held regular image. Preserve observed bytes before repair.
BlockRestoreResult recoverInterruptedImageFd(int target,int directory,const std::string& leaf,std::uint64_t bytes,const std::string& sourceSha,const std::string& preimageSha,const std::string& observedSha,const std::function<bool()>& revalidate);
}
}
