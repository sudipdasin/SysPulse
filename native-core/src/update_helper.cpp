// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/update_check.hpp"
#include <string_view>
int main(int argc,char** argv){if(argc==2&&std::string_view(argv[1])=="--status")return syspulse::native::nativeRecoveryStatus();if(argc==3&&std::string_view(argv[1])=="--reconcile")return syspulse::native::reconcileNativeUpdate(argv[2]);if(argc==3&&std::string_view(argv[1])=="--recover")return syspulse::native::recoverNativeUpdate(argv[2]);return argc==2?syspulse::native::installNativeUpdate(argv[1]):2;}
