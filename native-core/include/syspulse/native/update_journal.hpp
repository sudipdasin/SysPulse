// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <sys/types.h>
namespace syspulse::native {
struct UpdateJournal {
    std::string phase, previous, candidate, token, releaseDigest, candidateDigest, archive;
    std::int64_t issued{}, accepted{};
};
enum class JournalStatus { Missing, Valid, Unsafe };
struct JournalRead { JournalStatus status; UpdateJournal record; };
// Parent is trusted by the caller; leaf must be owned and private.
bool ensureJournalDirectory(const std::filesystem::path&,uid_t);
JournalRead readUpdateJournal(const std::filesystem::path&,uid_t);
bool persistUpdateJournal(const std::filesystem::path&,uid_t,const UpdateJournal&);
bool updateJournalAllows(const UpdateJournal&,const UpdateJournal&);
bool journalUncertain(const UpdateJournal&);
bool journalVersionAtLeast(const std::string&,const std::string&);
}
