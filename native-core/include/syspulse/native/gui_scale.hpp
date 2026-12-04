// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <initializer_list>
#include <optional>
#include <string_view>
namespace syspulse::native {
inline constexpr std::optional<int> parseGuiScale(std::string_view value){
    if(value=="100")return 100;
    if(value=="125")return 125;
    if(value=="150")return 150;
    if(value=="175")return 175;
    if(value=="200")return 200;
    return {};
}
inline constexpr std::optional<int> parseScalePreference(std::string_view v){if(v=="SPUS1:AUTO\n")return 0;if(v.size()!=10||v.substr(0,6)!="SPUS1:"||v.back()!='\n')return {};return parseGuiScale(v.substr(6,3));}
int loadGuiScalePreference();
bool saveGuiScalePreference(int);
constexpr int guiScaleForDpi(int dpi){return dpi>=180?200:dpi>=156?175:dpi>=132?150:dpi>=108?125:100;}
constexpr int logicalPixels(int physical,int scale){return static_cast<int>(static_cast<long long>(physical)*100/scale);}
constexpr int physicalPixels(int logical,int scale){return static_cast<int>((static_cast<long long>(logical)*scale+99)/100);}
constexpr int fitGuiScale(int wanted,int w,int h){for(int scale:{200,175,150,125,100})if(scale<=wanted&&w>=physicalPixels(700,scale)&&h>=physicalPixels(620,scale))return scale;return 100;}
}
