// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "syspulse/native/maintenance.hpp"
#include <functional>
#include <iosfwd>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace syspulse::native {
struct UsbPowerState { std::string id, identity, mode; bool operator==(const UsbPowerState& o)const{return id==o.id&&identity==o.identity&&mode==o.mode;} bool operator!=(const UsbPowerState& o)const{return !(*this==o);} };
bool validUsbPort(std::string_view);
bool usbHidOnly(std::string_view deviceClass,unsigned configurations,unsigned expected,const std::vector<std::string>& interfaces,bool bootInput);
std::optional<UsbPowerState> readUsbPower(std::string_view);
std::optional<std::string> usbPowerToken(const UsbPowerState&,std::string_view target);
bool validUsbPowerToken(std::string_view);
Result recoverUsbPower(std::string_view);
std::string usbPowerInventory();
struct UsbTrialServices {
 std::function<bool()> safe;
 std::function<std::optional<UsbPowerState>()> read;
 std::function<bool()> intent;
 std::function<bool(const std::string&)> apply;
 std::function<void()> wait;
};
// Verified setting only, not proof of functional recovery; journal retained for decision.
int executeUsbPowerTrial(const UsbPowerState&,std::string_view,std::istream&,std::ostream&,const UsbTrialServices&);
int runUsbPowerRecovery(const std::string&,std::istream&,std::ostream&);
}
