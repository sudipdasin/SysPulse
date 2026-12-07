// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <functional>
#include <string>
#include <vector>
namespace syspulse::native::adapter {
using Receive=std::function<bool(const unsigned char*,std::size_t)>;
using Stop=std::function<bool()>;
// Fixed, ordinary-account adapter. Keeps the shared slot lock for the complete
// transport call; no shell, inherited rclone configuration, or generic command API.
bool available();
bool invoke(std::vector<std::string> args,const Receive& receive,const Stop& stop,bool browser=false);
#ifdef SYSPULSE_ADAPTER_FIXTURE
// Available only in the uninstalled fixture executable, never in product builds.
bool fixture(std::vector<std::string> args,const Receive& receive,const Stop& stop,const std::string& source,const std::string& signer);
#endif
}
