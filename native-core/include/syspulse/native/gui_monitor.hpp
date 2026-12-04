// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "syspulse/native/gui_scale.hpp"
#include <algorithm>
#include <cstdint>
#include <vector>
namespace syspulse::native {
struct MonitorGeometry { int x,y,w,h,mmW,mmH; bool primary; bool aggregate=false; };
struct MonitorChoice { int w,h,scale; };
inline std::optional<MonitorChoice> chooseMonitor(const std::vector<MonitorGeometry>& monitors,int x,int y,int w,int h,int globalScale){
    if(monitors.empty()||monitors.size()>64||w<=0||h<=0)return {};
    // A virtual RandR layout can contain the full framebuffer plus explicit monitors.
    // Do not let that synthetic aggregate win an overlap comparison.
    const auto explicitCount=std::count_if(monitors.begin(),monitors.end(),[](const auto& m){return !m.aggregate&&m.w>=700&&m.h>=620&&m.w<=32768&&m.h<=32768;});
    const MonitorGeometry* best=nullptr;std::int64_t maxArea=0;
    for(const auto& m:monitors){if((m.aggregate&&explicitCount>=2)||m.w<700||m.h<620||m.w>32768||m.h>32768)continue;
        const auto a=std::max<std::int64_t>(0,std::min<std::int64_t>(std::int64_t(x)+w,std::int64_t(m.x)+m.w)-std::max(x,m.x));
        const auto b=std::max<std::int64_t>(0,std::min<std::int64_t>(std::int64_t(y)+h,std::int64_t(m.y)+m.h)-std::max(y,m.y));
        if(a*b>maxArea||(a*b==maxArea&&a*b>0&&m.primary&&best&&!best->primary)){maxArea=a*b;best=&m;}
    }
    if(!best)return {};
    int scale=globalScale;
    // Single screen respects desktop Xft.dpi. Multi-monitor physical estimates are used only when plausible.
    if(monitors.size()>1&&best->mmW>=50&&best->mmW<=3000&&best->mmH>=50&&best->mmH<=3000){
        const int dx=best->w*254/(best->mmW*10),dy=best->h*254/(best->mmH*10);
        if(dx>=72&&dx<=384&&dy>=72&&dy<=384&&std::max(dx,dy)*100<=std::min(dx,dy)*120)scale=guiScaleForDpi((dx+dy)/2);
    }
    return MonitorChoice{std::max(700,best->w-40),std::max(620,best->h-60),scale};
}
}
