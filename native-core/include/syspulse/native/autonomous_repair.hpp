// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>
#include <string_view>
#include <optional>
#include <functional>
#include <iosfwd>
#include <tuple>
#include "syspulse/native/maintenance.hpp"
namespace syspulse::native {
struct AudioUnitState {
    std::string id,load,active,sub,result,enabled,fragment,dropins,invocation,job,needReload;
    unsigned pid{};
    auto fields() const {return std::tie(id,load,active,sub,result,enabled,fragment,dropins,invocation,job,needReload,pid);}
    bool operator==(const AudioUnitState& other) const {return fields()==other.fields();}
    bool operator!=(const AudioUnitState& other) const {return !(*this==other);}
};
inline constexpr unsigned repairServiceCount=10;
const char* audioRepairUnit(unsigned slot); // stable historical API, now includes system services
bool repairServiceSystem(unsigned slot);
// Empty priority-filtered journal is admissible only with separate positive
// proof of current-boot kernel-journal visibility. Unknown remains a hold.
bool repairKernelEvidenceSafe(const std::optional<std::string>& priority,const std::optional<std::string>& visibility);
bool autonomousStorageSafe();
std::optional<std::string> stockServiceRecoveryToken(unsigned slot,const AudioUnitState&);
std::optional<unsigned> stockServiceRecoverySlot(std::string_view);
Result recoverStockSystemService(std::string_view token);
std::optional<AudioUnitState> parseAudioUnitState(unsigned slot,std::string_view);
enum class ServiceDisposition { Eligible, NoEligibleFault, Unresolved };
ServiceDisposition repairServiceDisposition(unsigned slot,const AudioUnitState&);
bool eligibleAudioRepair(unsigned slot,const AudioUnitState&);
bool verifiedAudioRepair(unsigned slot,const AudioUnitState& before,const AudioUnitState& a,const AudioUnitState& b);
std::optional<AudioUnitState> readAudioRepairUnit(unsigned slot);
std::string audioRepairPlanReport();
struct AudioRepairServices {
    std::function<bool()> safe;
    std::function<std::optional<AudioUnitState>()> read;
    std::function<bool()> intent;
    std::function<bool()> start;
    std::function<void()> wait;
    std::function<bool()> complete;
};
// One reviewed attempt. Uncertain outcomes retain the intent and never retry.
int executeAudioRepair(unsigned slot,const AudioUnitState&,std::istream&,std::ostream&,const AudioRepairServices&);
int runAutonomousRepair(std::istream&,std::ostream&);
struct PackageRecoveryPlan {std::string token,preview;};
std::optional<PackageRecoveryPlan> packageRecoveryPlan(const Result&);
struct PackageRecoveryServices {
    std::function<bool()> safe;
    std::function<std::optional<PackageRecoveryPlan>()> preview;
    std::function<bool(const PackageRecoveryPlan&)> intent;
    std::function<bool(const std::string&)> apply;
    std::function<bool()> verify;
    std::function<bool()> complete;
};
int executePackageRecovery(const PackageRecoveryPlan&,std::istream&,std::ostream&,const PackageRecoveryServices&);
int runAutonomousPackageRepair(std::istream&,std::ostream&);
// Packages before services; stop after any unknown, refused or pending stage.
int executeRepairSequence(std::istream&,std::ostream&,const std::function<int()>& packages,const std::function<int()>& services);
int runAutonomousRepairSequence(std::istream&,std::ostream&);
// One visit per known slot. 4 = unresolved evidence, 3 = no eligible fault.
// Any uncertain mutation or refused action stops all subsequent stages.
int executeRepairSweep(std::istream&,std::ostream&,const std::function<int()>& packages,const std::function<int(unsigned)>& service);
// Final read-only pass: check all service samples twice, package consistency and
// recovery safety at both boundaries. A previously repaired service must still
// be running. No mutation or retry is performed by this gate.
bool verifyRepairSweepOutcome(std::ostream&,const std::function<bool()>& safe,
 const std::function<bool()>& packages,const std::function<std::optional<AudioUnitState>(unsigned)>& read,
 const std::function<void()>& wait,const std::function<bool(unsigned)>& repaired);
enum class DnsProbe { Resolved, Failed, Unknown };
bool validDnsHost(std::string_view);
std::optional<std::string> dnsRecoveryToken(std::string_view,const AudioUnitState&);
bool validDnsRecoveryToken(std::string_view);
std::optional<AudioUnitState> readDnsResolver();
DnsProbe probeDnsHost(std::string_view);
Result recoverDnsCache(std::string_view);
struct DnsRecoveryServices {
 std::function<bool()> safe;
 std::function<std::optional<AudioUnitState>()> resolver;
 std::function<DnsProbe()> probe;
 std::function<bool(const std::string&)> intent;
 std::function<bool(const std::string&)> flush;
 std::function<void()> wait;
 std::function<bool()> complete;
};
int executeDnsRecovery(std::string_view,std::istream&,std::ostream&,const DnsRecoveryServices&);
int runDnsRecovery(const std::string&,std::istream&,std::ostream&);
std::string autonomousRepairPlanReport();
}
