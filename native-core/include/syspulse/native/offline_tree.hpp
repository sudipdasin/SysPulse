// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <iosfwd>
#include <string>
namespace syspulse::native {
// Root-only offline staged OS tree. No live-root access, mounting, or overwrite.
// For backup, WORKSPACE/source must be quiescent; a mounted source must be read-only.
int runOfflineTreeArchive(const std::string& workspace,const std::string& archive,const std::string& expected,std::istream&,std::ostream&);
int runOfflineTreeRollback(const std::string& workspace,const std::string& archive,const std::string& expected,std::istream&,std::ostream&);
enum class OfflineRollbackAction { Inspect, Undo, Resume };
int runOfflineTreeRollbackState(const std::string& workspace,const std::string& transaction,const std::string& before,const std::string& after,OfflineRollbackAction action,std::istream&,std::ostream&);
}
