// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace syspulse::native {
struct QueueEvidence {
    std::optional<bool> rotational;
    std::optional<std::string> scheduler;
    std::optional<std::uint64_t> readAheadKiB, discardBytes;
};
std::optional<std::string> activeScheduler(std::string_view);
QueueEvidence parseQueueEvidence(std::string_view rotation,std::string_view scheduler,std::string_view ahead,std::string_view discard);
struct DeviceHealth { bool available{},partial{}; std::vector<QueueEvidence> queues; };
DeviceHealth collectDeviceHealth();
std::string deviceHealthReport(const DeviceHealth&);
struct NetworkHealth { unsigned interfaces{}; std::uint64_t rxErrors{},txErrors{},rxDrops{},txDrops{}; };
std::optional<NetworkHealth> parseNetworkHealth(std::string_view);
std::optional<NetworkHealth> collectNetworkHealth();
std::string networkHealthReport(const std::optional<NetworkHealth>&);
}
