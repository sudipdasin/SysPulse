// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "syspulse/native/maintenance.hpp"
#include <array>
#include <string_view>
namespace syspulse::native {
// Stable wire names, never raw shell, executable, numeric enum, or argv input.
struct AdminRoute { std::string_view id; Operation operation; bool argument; };
inline constexpr std::array<AdminRoute,27> adminRoutes{{
 {"apt-preview-clean",Operation::PreviewClean,false},{"apt-refresh",Operation::Refresh,false},
 {"apt-clean",Operation::Clean,false},{"apt-check",Operation::CheckPackages,false},
 {"dpkg-configure",Operation::ConfigurePackages,false},{"apt-preview-upgrade",Operation::PreviewUpgrade,false},
 {"apt-apply-upgrade",Operation::ApplyUpgrade,true},{"apt-preview-repair",Operation::PreviewRepair,false},
 {"apt-apply-repair",Operation::ApplyRepair,true},{"trim-preview",Operation::PreviewTrim,false},
 {"trim-root",Operation::TrimRoot,false},{"compression-enable",Operation::EnableCompression,false},
 {"compression-disable",Operation::DisableCompression,false},{"service-start",Operation::StartSystemService,true},
 {"service-stop",Operation::StopSystemService,true},{"service-restart",Operation::RestartSystemService,true},
 {"firewall-status",Operation::FirewallStatus,false},{"native-update-install",Operation::InstallNativeUpdate,true},{"protected-root-scan",Operation::ProtectedRootScan,false},{"trim-timer-enable",Operation::TrimTimerEnable,false},{"trim-timer-disable",Operation::TrimTimerDisable,false},{"recover-stock-service",Operation::RecoverStockSystemService,true},{"apt-autonomous-repair",Operation::ApplyAutonomousPackageRepair,true},{"recover-dns-cache",Operation::RecoverDnsCache,true},{"recover-usb-power",Operation::RecoverUsbPower,true},{"system-snapshot-create",Operation::CreateSystemSnapshot,false},{"apt-recovery-health",Operation::VerifyPackageRecovery,false}
}};
struct AdminRequest { Operation operation; std::string argument; };
// Parses one complete frame without its terminating newline. No execution.
inline std::optional<AdminRequest> parseAdminRequest(std::string_view frame){
    if(frame.empty()||frame.size()>256)return {};
    for(unsigned char c:frame)if(c<32||c>126)return {};
    const auto pos=frame.find(' ');const auto id=frame.substr(0,pos);
    const auto arg=pos==std::string_view::npos?std::string_view{}:frame.substr(pos+1);
    for(const auto& r:adminRoutes)if(r.id==id){
        if(r.argument!=(pos!=std::string_view::npos)|| (r.argument&&(arg.empty()||arg.find(' ')!=arg.npos)))return {};
        auto c=commandFor(r.operation,std::string(arg));
        if(!c||!c->admin||c->exe!="/usr/bin/pkexec"||c->args.empty())return {};
        return AdminRequest{r.operation,std::string(arg)};
    }
    return {};
}
inline std::optional<std::string> encodeAdminRequest(const AdminRequest& request){
    for(const auto& r:adminRoutes)if(r.operation==request.operation){
        std::string frame(r.id);if(r.argument)frame+=' '+request.argument;else if(!request.argument.empty())return {};
        if(parseAdminRequest(frame))return frame;
    }return {};
}
// Pure lifecycle model: only the authenticated transport may call authenticated().
// No actual authorization is granted by this component; no replay or auto retry.
class AdminLifecycle {
public: enum class State{Locked,Authenticating,Ready,InFlight,Uncertain};
private: State state_{State::Locked};
public:
    State state()const noexcept{return state_;}
    bool beginAuthentication()noexcept{if(state_!=State::Locked)return false;state_=State::Authenticating;return true;}
    bool authenticated()noexcept{if(state_!=State::Authenticating)return false;state_=State::Ready;return true;}
    bool dispatch(const AdminRequest& request){if(state_!=State::Ready||!encodeAdminRequest(request))return false;state_=State::InFlight;return true;}
    bool reply()noexcept{if(state_!=State::InFlight)return false;state_=State::Ready;return true;}
    void disconnected()noexcept{if(state_==State::InFlight||state_==State::Uncertain)state_=State::Uncertain;else state_=State::Locked;}
    bool lock()noexcept{if(state_==State::InFlight||state_==State::Uncertain)return false;state_=State::Locked;return true;}
    // Explicit operator acknowledgement after inspecting system state, not retry.
    bool acknowledgeUncertain()noexcept{if(state_!=State::Uncertain)return false;state_=State::Locked;return true;}
};
}
