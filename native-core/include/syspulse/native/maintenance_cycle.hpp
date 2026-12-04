// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <functional>
#include <iosfwd>
#include <string>
#include <optional>
#include <string_view>
namespace syspulse::native {
// Trusted, typed native callbacks only; no AI-supplied commands or paths.
struct MaintenanceCycleServices {
 std::function<bool()> safe;
 std::function<std::string(bool)> diagnose;
 std::function<std::optional<std::string>()> review,backup;
 std::function<bool()> apply,verify,exactRecovery,restore,retain;
 std::function<bool(const std::string&)> receipt;
};
enum class MaintenanceCycleState { Retained=0, Pending=1, Refused=2, Restored=3 };
MaintenanceCycleState executeMaintenanceCycle(std::istream&,std::ostream&,const MaintenanceCycleServices&);
struct SystemMaintenanceServices {
 std::function<bool()> safe;
 std::function<std::string(bool)> diagnose;
 std::function<std::optional<std::string>()> backup;
 std::function<bool(const std::string&)> receipt;
 std::function<int()> repair;
};
int executeSystemMaintenanceCycle(std::istream&,std::ostream&,const SystemMaintenanceServices&);
int runSystemMaintenanceCycle(std::istream&,std::ostream&);
int runMaintenanceCycle(std::string_view,std::istream&,std::ostream&);
}
