// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>
#include <string_view>
namespace syspulse::native {
// Read-only, built-in, independently authored reference definitions. Not repair authority.
std::string knowledgeSearch(std::string_view query,std::string_view format="text");
std::string knowledgeForCheck(unsigned id);
}
