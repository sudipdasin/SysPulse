// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/update_check.hpp"
int main(int argc,char** argv){return argc==2?syspulse::native::installNativeUpdate(argv[1]):2;}
