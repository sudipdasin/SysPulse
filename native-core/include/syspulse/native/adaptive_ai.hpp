// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <set>
#include "syspulse/native/intelligent_diagnosis.hpp"
namespace syspulse::native {
namespace adaptive {
inline constexpr unsigned ProviderCount=5, CaseCount=24;
struct Route {unsigned provider{};std::string model,actual;unsigned progress{},rounds{};std::int64_t firstDay{-1},qualifiedAt{},lastTest{},blockedUntil{};unsigned latencyMs{};};
struct State {std::array<std::int64_t,ProviderCount> next{},catalogAt{};std::vector<Route> routes;};
struct Reply {long http{};std::string body,status;unsigned elapsedMs{};std::int64_t retryAfter{};};
using Transport=std::function<Reply(unsigned,bool,std::string_view)>; // false=catalog, true=chat; fixed origins only
using Persist=std::function<bool(const State&)>;
struct Answer {std::string actual;std::set<unsigned> checks;};
struct Cycle {AnonymousPanel votes{};std::array<std::string,5> names{};std::optional<std::string> synthesis;std::string log;};
std::string_view providerName(unsigned);
std::vector<std::string> discover(unsigned,std::string_view);
std::optional<std::string> serialize(const State&);
std::optional<State> deserialize(std::string_view);
std::string qualificationRequest(const Route&);
std::optional<std::string> qualify(const Route&,std::string_view);
std::optional<Answer> advisory(const Route&,std::string_view response,std::string_view report);
std::vector<std::size_t> ranked(const State&,std::int64_t now);
Cycle cycle(State&,std::int64_t now,std::string_view report,const Transport&,const Persist&,bool qualificationOnly=false);
std::string inventory(const State&,std::int64_t now);
std::optional<std::string> reviewArchive(const std::string& path);
}
// Explicitly consented native qualification. No shell, Python or automatic startup requests.
std::string adaptiveAiStatus();
std::string adaptiveAiQualification();
std::string adaptiveAiDiagnosis(std::string_view report);
}
