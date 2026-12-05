// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <optional>
#include <cstddef>
namespace syspulse::native {
enum class GuiPage { Overview, Performance, Processes, Storage, Startup, Services, SystemTools, Network, Recovery, Reports, AiRecovery };
struct GuiNav { GuiPage page; const char* shortLabel; const char* label; };
inline constexpr std::array<GuiNav,11> guiPages{{
 {GuiPage::Overview,"OV","System overview"},{GuiPage::Performance,"PF","Performance"},{GuiPage::Processes,"PM","Task manager"},{GuiPage::Storage,"ST","Storage & cleanup"},
 {GuiPage::Startup,"SU","Startup apps"},{GuiPage::Services,"SV","Packages & services"},{GuiPage::SystemTools,"TO","System tools"},
 {GuiPage::Network,"NW","Network & power"},{GuiPage::Recovery,"RE","Backup & recovery"},{GuiPage::Reports,"RP","Desktop & reports"},{GuiPage::AiRecovery,"AI","AI diagnosis & recovery"}
}};
struct GuiRect {int x{},y{},w{},h{}; constexpr bool contains(int a,int b)const noexcept{return a>=x&&b>=y&&a-x<w&&b-y<h;}
 constexpr bool operator==(const GuiRect& r)const noexcept{return x==r.x&&y==r.y&&w==r.w&&h==r.h;}};
constexpr int metricColumns(int content) noexcept{return content>=840?4:2;}
constexpr int metricsBottom(int content) noexcept{return 153+4/metricColumns(content)*88;}
// Reserve a timeline only when at least five detail rows can still fit.
constexpr int performanceHistoryHeight(int content,int height) noexcept{return content>=840&&height-metricsBottom(content)-135-64>=5*27+144?144:0;}
constexpr int performanceRows(int content,int height) noexcept{const int rows=(height-135-metricsBottom(content)-64-performanceHistoryHeight(content,height))/27;return rows<1?1:rows>12?12:rows;}
constexpr std::size_t lastPage(std::size_t count,std::size_t rows) noexcept{return count&&rows?(count-1)/rows:0;}
// Shared draw/hit geometry. Grouped actions stay fully visible at 700x620.
inline constexpr std::array<std::array<int,8>,4> toolGroups{{
 {{0,1,2,11,12,13,6,10}},{{3,4,5,18,19,20,-1,-1}},{{7,8,9,14,15,16,17,-1}},{{21,22,23,24,25,26,-1,-1}}
}};
struct ToolGrid {
 int width,group;
 constexpr int columns()const noexcept{return width>=900?3:2;}
 constexpr GuiRect tab(int i)const noexcept{const int w=(width-100)/4;return {38+i*(w+8),188,w,30};}
 constexpr GuiRect tile(int i)const noexcept{const int n=columns(),w=(width-76-(n-1)*8)/n;return {38+(i%n)*(w+8),226+(i/n)*54,w,48};}
 constexpr int count()const noexcept{return group==0?8:group==2?7:6;}
 constexpr int end()const noexcept{return 226+((count()+columns()-1)/columns())*54;}
 constexpr int hit(int x,int y)const noexcept{if(group<0||group>=4)return -1;for(int i=0;i<count();++i)if(tile(i).contains(x,y))return toolGroups[group][i];return -1;}
};
struct DesktopGrid {
 int width,group;
 constexpr GuiRect tab(int i)const noexcept{const int w=(width-84)/2;return {38+i*(w+8),188,w,30};}
 constexpr GuiRect tile(int i)const noexcept{const int w=(width-92)/3;return {38+(i%3)*(w+8),226+(i/3)*54,w,48};}
 constexpr int hit(int x,int y)const noexcept{if(group<0||group>1)return -1;for(int i=0;i<6;++i)if(tile(i).contains(x,y))return group*6+i;return -1;}
};
// Shared drawing and hit testing for the local reports toolbar.
struct ReportToolbar {
 int width;
 constexpr GuiRect button(int i)const noexcept{const int w=(width-108)/4;return {38+i*(w+8),344,w,30};}
 constexpr int hit(int x,int y)const noexcept{for(int i=0;i<4;++i)if(button(i).contains(x,y))return i;return -1;}
};
constexpr int toolOutputRows(int width,int height,int group) noexcept{const int rows=(height-84-(ToolGrid{width,group}.end()+59))/15+1;return rows<1?1:rows>16?16:rows;}
inline constexpr std::array<GuiPage,4> quickPages{{GuiPage::Startup,GuiPage::Services,GuiPage::Storage,GuiPage::Reports}};
constexpr GuiRect quickTile(int width,int i)noexcept{const int w=(width-76-3*8)/4;return {38+i*(w+8),metricsBottom(width)+162,w,44};}
constexpr bool showQuickTools(int width,int height)noexcept{return height-metricsBottom(width)>=320;}
struct GuiLayout {
 int sidebar{},content{};
 explicit constexpr GuiLayout(int width):sidebar(width>=1100?228:width>=700?52:0),content(width-sidebar){}
 constexpr bool expanded()const noexcept{return sidebar>=200;}
 constexpr int navY(std::size_t i)const noexcept{return 83+static_cast<int>(i)*39+(i>=4?20:0)+(i>=8?20:0);}
 constexpr std::optional<GuiPage> navHit(int x,int y)const noexcept{if(!sidebar)return {};for(std::size_t i=0;i<guiPages.size();++i)if(GuiRect{8,navY(i),sidebar-16,36}.contains(x,y))return guiPages[i].page;return {};}
};
}
