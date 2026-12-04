// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <chrono>
#include <cstdint>
#include <functional>
#include <iosfwd>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
namespace syspulse::native {
// Local, single-operation review transport. No approval is inferred from output.
struct RepairReviewSnapshot {
    std::string transcript;
    std::uint64_t request{};
    bool running{}, waiting{}, cancelled{}, overflow{};
    int result{-1};
};
class RepairReviewSession {
public:
    using Worker=std::function<int(std::istream&,std::ostream&)>;
    explicit RepairReviewSession(std::size_t cap=65536,std::chrono::milliseconds timeout=std::chrono::minutes(3));
    ~RepairReviewSession();
    RepairReviewSession(const RepairReviewSession&)=delete;
    RepairReviewSession& operator=(const RepairReviewSession&)=delete;
    bool start(Worker);
    RepairReviewSnapshot snapshot() const;
    // Submit only a single explicit ASCII answer to the currently waiting read.
    // The native repair worker independently validates its expected exact token.
    bool submit(std::uint64_t request,const std::string& answer);
    void cancel() noexcept;
    bool active() const;
private:
    struct State;
    std::shared_ptr<State> state_;
    std::thread worker_;
    std::mutex lifecycle_;
};
}
