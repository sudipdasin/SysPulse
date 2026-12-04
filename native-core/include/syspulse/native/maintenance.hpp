// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <optional>
#include <memory>
#include <future>
#include <string>
#include <vector>
namespace syspulse::native {
enum class Operation { Audit, PreviewClean, Refresh, Clean, ListServices, StartService, StopService, CheckPackages, ConfigurePackages, PreviewUpgrade, ApplyUpgrade, PreviewRepair, ApplyRepair, DiskInventory, FailedServices, PreviewTrim, TrimRoot, EnableCompression, DisableCompression, ListSystemServices, StartSystemService, StopSystemService, RestartSystemService, RestartUserService, NetworkStatus, NetworkRoutes, SocketStatus, WifiStatus, WifiEnable, WifiDisable, PowerStatus, PowerBalanced, PowerSaver, PowerPerformance, JournalErrors, KernelErrors, FirewallStatus, TimerStatus, OfflineInventory, OfflineInfo, OfflineCheck, OfflineRepair, DiagnoseJournal, InstallNativeUpdate, ProtectedRootScan, BootTiming, CompositorStatus, CompositorEnable, CompositorDisable, TrimTimerStatus, TrimTimerEnable, TrimTimerDisable, ListFailedUserServices, ListFailedSystemServices, RecoverStockSystemService, ApplyAutonomousPackageRepair, RecoverDnsCache, RecoverUsbPower, CreateSystemSnapshot, VerifyPackageRecovery };
// Routine actions open their matching preview when no fresh review exists.
constexpr Operation routineAction(Operation requested,bool ready) noexcept {
    if(ready)return requested;
    switch(requested){case Operation::Clean:return Operation::PreviewClean;case Operation::ApplyUpgrade:return Operation::PreviewUpgrade;case Operation::ApplyRepair:return Operation::PreviewRepair;case Operation::TrimRoot:return Operation::PreviewTrim;default:return requested;}
}
// Nonessential mutation routes are held when filesystem evidence is unsafe.
constexpr bool storageSensitive(Operation op) noexcept {
    switch(op){case Operation::RecoverUsbPower:case Operation::RecoverDnsCache:case Operation::ApplyAutonomousPackageRepair:case Operation::RecoverStockSystemService:case Operation::Clean:case Operation::Refresh:case Operation::ConfigurePackages:case Operation::ApplyUpgrade:case Operation::ApplyRepair:case Operation::TrimRoot:case Operation::EnableCompression:case Operation::DisableCompression:case Operation::TrimTimerEnable:case Operation::PowerBalanced:case Operation::PowerSaver:case Operation::PowerPerformance:case Operation::CompositorEnable:case Operation::CompositorDisable:case Operation::InstallNativeUpdate:case Operation::StartService:case Operation::StopService:case Operation::RestartUserService:case Operation::StartSystemService:case Operation::StopSystemService:case Operation::RestartSystemService:return true;default:return false;}
}
struct Command { std::string exe; std::vector<std::string> args; bool admin{}; };
std::optional<Command> commandFor(Operation, const std::string& unit={});
bool serviceMutation(Operation) noexcept;
std::optional<std::vector<std::string>> serviceEvidenceArguments(bool system,const std::string& unit,bool journal);
std::string selectedServiceEvidence(bool system,const std::string& unit);
bool needsPostCheck(Operation) noexcept;
// Exact state checks: no command or model output can authorize an action.
bool serviceStateMatches(Operation, const std::string& unit, const std::string& output);
std::string verifyMaintenanceOutcome(Operation, const std::string& unit);
struct Service { std::string name,state; };
std::vector<Service> parseServices(const std::string&);
struct Result { int code{-1}; bool truncated{}; std::string output; };
// Exact read-back of requested reversible settings. No success inference from exit code alone.
bool routineStateMatches(Operation requested,const Result& result);
class AdminSession;
class Job { std::unique_ptr<AdminSession> admin_; std::future<Result> adminJob_; bool adminFault_=false; int pid_=-1, fd_=-1; bool exited_=false; Result result_; public: Job(); ~Job(); Job(const Job&)=delete; Job& operator=(const Job&)=delete; bool start(const Command&); bool active()const{return pid_>0||adminJob_.valid();} bool lockAdmin(); std::string adminStatus() const; std::optional<Result> poll(); };
}
