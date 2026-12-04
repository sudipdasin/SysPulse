// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/gui_scale.hpp"
#include <cstdlib>
#include <iostream>
using namespace syspulse::native;
int main(){unsigned n=0;auto check=[&](bool ok){++n;if(!ok){std::cerr<<"scale assertion "<<n<<" failed\n";std::exit(1);}};
for(int scale:{100,125,150,175,200}){check(parseGuiScale(std::to_string(scale))==scale);for(int x=0;x<3000;++x)check(logicalPixels(physicalPixels(x,scale),scale)==x);check(fitGuiScale(scale,physicalPixels(700,scale),physicalPixels(620,scale))==scale);}
for(auto s:{"","99","201","125.0","-100","100x"," 150","1000000"})check(!parseGuiScale(s));
check(guiScaleForDpi(96)==100);check(guiScaleForDpi(120)==125);check(guiScaleForDpi(144)==150);check(guiScaleForDpi(168)==175);check(guiScaleForDpi(192)==200);
check(fitGuiScale(200,1920,1080)==150);check(fitGuiScale(200,1366,768)==100);check(fitGuiScale(150,700,620)==100);check(fitGuiScale(200,3840,2160)==200);
std::cout<<n<<" scale assertions passed\n";}
