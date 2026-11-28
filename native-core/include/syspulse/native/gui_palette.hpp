// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "syspulse/native/gui_search.hpp"
namespace syspulse::native {
struct PaletteLayout {
    GuiRect panel{}, field{};
    int rowTop{}, rowHeight{34};
    explicit PaletteLayout(int width,int height) noexcept {
        if(width<700||height<620)return;
        const int w=std::min(width-48,600),h=500;
        panel={(width-w)/2,(height-h)/2,w,h};
        field={panel.x+20,panel.y+58,w-40,38}; rowTop=panel.y+108;
    }
    GuiRect row(std::size_t i) const noexcept {
        if(panel.w<=0||i>=guiPages.size())return {};
        return {panel.x+20,rowTop+static_cast<int>(i)*rowHeight,panel.w-40,rowHeight};
    }
    std::optional<std::size_t> hit(int x,int y,std::size_t count) const noexcept {
        for(std::size_t i=0;i<std::min(count,guiPages.size());++i)if(row(i).contains(x,y))return i;
        return {};
    }
};
class GuiPalette {
    bool active_{}; std::string query_; std::vector<GuiSearchHit> hits_; std::size_t selected_{};
    void refresh(){hits_=guiSearch(query_);selected_=0;}
public:
    bool open(bool allowed){if(!allowed)return false;query_.clear();refresh();active_=true;return true;}
    void close() noexcept {active_=false;query_.clear();hits_.clear();selected_=0;}
    bool active()const noexcept{return active_;}
    const std::string& query()const noexcept{return query_;}
    const std::vector<GuiSearchHit>& hits()const noexcept{return hits_;}
    std::size_t selected()const noexcept{return selected_;}
    void append(std::string_view input){if(!active_)return;for(char ch:input){if(query_.size()==128)break;if(ch>=32&&ch<127)query_+=ch;}refresh();}
    void backspace(){if(active_&&!query_.empty()){query_.pop_back();refresh();}}
    void move(int direction) noexcept {if(!active_||hits_.empty())return;const auto n=hits_.size();if(direction>0)selected_=(selected_+1)%n;else if(direction<0)selected_=(selected_+n-1)%n;}
    std::optional<GuiPage> choose(std::size_t index) noexcept {if(!active_||index>=hits_.size())return {};const auto page=hits_[index].page;close();return page;}
    std::optional<GuiPage> accept() noexcept {return choose(selected_);}
};
}
