// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>
#include <string_view>
#include <vector>
namespace syspulse::native {
bool smartDiskName(std::string_view);
std::vector<std::string> smartReadArguments(std::string_view);
std::string smartLiveAssessment(std::string_view,unsigned,bool capped=false);
std::string smartLiveReport(const std::string& disk={});
}
