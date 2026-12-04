// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "syspulse/native/gui_layout.hpp"
#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <vector>
namespace syspulse::native {
// Navigation only: never execute an action or bypass a review/privilege gate.
inline constexpr std::array<std::string_view,11> guiSearchAliases{{
 "home dashboard health summary", "cpu ram memory swap zram disk throughput network rates graphs cores", "process processes pid task explorer applications terminate", "disk storage filesystem partition smart cleanup cache files", "autostart login startup applications", "systemd daemon service package software apt update upgrade", "diagnostics maintenance optimize repair memory tools", "wifi ethernet battery power network connection", "backup restore recovery copy", "desktop xfce input keyboard touchpad report export updates", "ai diagnosis ollama advisory full recovery"
}};
inline std::string guiSearchNormalize(std::string_view raw) {
    std::string out; out.reserve(128);
    for(char ch:raw.substr(0,128)) {
        if(ch>='A'&&ch<='Z')ch=static_cast<char>(ch-'A'+'a');
        if((ch>='a'&&ch<='z')||(ch>='0'&&ch<='9'))out+=ch;
        else if(!out.empty()&&out.back()!=' ')out+=' ';
    }
    if(!out.empty()&&out.back()==' ')out.pop_back();
    return out;
}
struct GuiSearchHit { GuiPage page; unsigned score; };
inline std::vector<GuiSearchHit> guiSearch(std::string_view input) {
    if(input.size()>128)return {};
    const auto query=guiSearchNormalize(input);
    if(query.empty()&&!input.empty()&&input.find_first_not_of(" \t\r\n")==std::string_view::npos) return guiSearch("");
    if(query.empty()&&!input.empty())return {};
    std::vector<GuiSearchHit> hits; hits.reserve(guiPages.size());
    for(std::size_t i=0;i<guiPages.size();++i) {
        const auto label=guiSearchNormalize(guiPages[i].label);
        const auto alias=guiSearchAliases[i];
        unsigned score=0; bool matched=true;
        for(std::size_t p=0;p<query.size();) {
            const auto end=query.find(' ',p); const auto token=std::string_view(query).substr(p,end==std::string::npos?query.size()-p:end-p);
            if(label.find(token)!=std::string::npos)score+=20;
            else if(alias.find(token)!=std::string_view::npos)score+=5;
            else {matched=false;break;}
            if(end==std::string::npos)break;
            p=end+1;
        }
        if(matched) {if(!query.empty()&&label==query)score+=100;else if(!query.empty()&&label.rfind(query,0)==0)score+=40;hits.push_back({guiPages[i].page,score});}
    }
    std::stable_sort(hits.begin(),hits.end(),[](const auto& a,const auto& b){return a.score>b.score;});
    return hits;
}
}
