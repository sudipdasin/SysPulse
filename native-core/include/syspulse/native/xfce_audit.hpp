// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace syspulse::native {
struct DesktopEntryEvidence {
    enum class State {Unknown,Excluded,Candidate,BusActivated};
    State state{State::Unknown};
    std::string executable,tryExec,module;
};
DesktopEntryEvidence desktopEntryEvidence(std::string_view text);
std::optional<std::vector<unsigned>> xfceIdArray(std::string_view text);
bool xfceModuleName(std::string_view value);
std::string xfceAdditionalEvidence(std::string_view panelPaths);
}
