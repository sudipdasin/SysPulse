// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace syspulse::native {
struct Technology { const char* id; const char* package; const char* executable; const char* stage; const char* purpose; };
const std::vector<Technology>& technologyCatalog();
const std::vector<std::string_view>& optionalTechnologyIds();
struct TechnologyProbe { const char* name; std::vector<std::string> arguments; };
std::vector<TechnologyProbe> technologyProbes(std::string_view group);
bool technologyGroup(std::string_view group);
using TechnologyAvailable=std::function<bool(const std::string&)>;
using TechnologyCapture=std::function<std::optional<std::string>(std::vector<std::string>)>;
std::string technologyReport(std::string_view group,const TechnologyAvailable&,const TechnologyCapture&);
std::string technologyReport(std::string_view group);
struct TechnologyPackageResult { int status; std::string report; };
std::vector<TechnologyProbe> technologyPackageProbes(std::string_view id);
TechnologyPackageResult technologyPackagePlan(std::string_view id,const TechnologyAvailable&,const TechnologyCapture&);
TechnologyPackageResult technologyPackagePlan(std::string_view id);
}
