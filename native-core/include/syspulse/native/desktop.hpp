// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "syspulse/native/health.hpp"
#include <array>
#include <string>
#include <string_view>
#include <vector>
namespace syspulse::native {
struct DesktopTool {const char* label;const char* path;};
const std::array<DesktopTool,12>& desktopTools() noexcept;
bool desktopAvailable(std::size_t index) noexcept;
class DesktopLauncher {
    std::vector<int> children_;
    int repairChild_{-1};
public:
    DesktopLauncher();
    void reap() noexcept;
    bool launch(std::size_t index);
    bool research();
    bool launchSoftware(bool advanced);
    bool launchCacheCleaner();
    bool launchTechnologySetup(std::string_view id);
    bool launchRepairPass(bool graphics=false);
    bool repairPassActive() const noexcept {return repairChild_>=0;}
};
std::string healthReport(const HealthEvidence&, const PressureEvidence&, const Inspection&);
struct ReportOutcome {bool published{},durable{};std::string path,message;bool needsSharedConsent{};};
// Explicit reports go to launch directory. Internal recovery receipts are protected account state.
// Shared export is only for separately reviewed diagnostic reports.
enum class ReportFormat { Text, Pdf };
ReportOutcome exportHealthReport(const std::string& text,ReportFormat format=ReportFormat::Text);
ReportOutcome savePrivateRepairReceipt(const std::string& text);
ReportOutcome exportSharedHealthReport(const std::string& text,ReportFormat format=ReportFormat::Text);
}
