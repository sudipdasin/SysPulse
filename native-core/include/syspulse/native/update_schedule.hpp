// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <chrono>
namespace syspulse::native {
// Only schedules discovery, never an install or administrator action.
class UpdateSchedule {
public:
    using Clock=std::chrono::steady_clock;
    using Time=Clock::time_point;
    explicit UpdateSchedule(Time now) noexcept: next_(now+std::chrono::seconds(10)) {}
    bool due(Time now,bool enabled,bool visible,bool idle) const noexcept {
        return enabled&&visible&&idle&&now>=next_;
    }
    void attempted(Time now) noexcept {next_=now+std::chrono::hours(6);}
    void enabled(Time now) noexcept {next_=now+std::chrono::seconds(10);}
private:
    Time next_;
};
// Private, fixed-name ordinary-account preference; invalid input fails closed.
bool automaticUpdateEnabled();
bool setAutomaticUpdateEnabled(bool enabled);
bool automaticPublicResearchEnabled();
bool setAutomaticPublicResearchEnabled(bool enabled);
}
