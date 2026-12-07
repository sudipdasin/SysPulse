// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <optional>
#include <string>
#include <string_view>
namespace syspulse::native {
bool pdfReportAvailable() noexcept;
std::optional<std::string> renderReportPdf(std::string_view report);
}
