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
// Focus indexes refer only to currently registered, enabled controls.
constexpr int nextGuiFocus(int current,int count,bool reverse) noexcept {
 if(count<=0)return -1;
 if(current<0||current>=count)return reverse?count-1:0;
 return reverse?(current==0?count-1:current-1):(current==count-1?0:current+1);
}
struct GuiRect {int x{},y{},w{},h{}; constexpr bool contains(int a,int b)const noexcept{return a>=x&&b>=y&&a-x<w&&b-y<h;}
 constexpr bool operator==(const GuiRect& r)const noexcept{return x==r.x&&y==r.y&&w==r.w&&h==r.h;}};
// Shared drawing and hit testing; retain all original route identifiers.
struct RecoverySelector {
 int width, route;
 constexpr int group() const noexcept{return route<9?-1:route<18?0:route<29?1:route<40?2:3;}
 static constexpr int first(int g) noexcept{return g<0?0:g==0?9:g==1?18:g==2?29:40;}
 static constexpr int count(int g) noexcept{return g<0||g==0?9:g==1||g==2?11:10;}
 constexpr GuiRect tab(int i) const noexcept{const int w=(width-80)/4;return {28+i*(w+8),83,w,30};}
 constexpr GuiRect button(int i) const noexcept{const int n=group()<0?3:4,w=(width-56-(n-1)*8)/n;return {28+(i%n)*(w+8),(group()<0?83:119)+(i/n)*36,w,30};}
 constexpr GuiRect field(int i) const noexcept{const int lx=width/3<280?width/3:280;return {28+lx,(group()<0?197:235)+i*38,width-56-lx,30};}
 constexpr int hit(int x,int y) const noexcept{if(group()>=0)for(int i=0;i<4;++i)if(tab(i).contains(x,y))return i==group()?route:first(i);for(int i=0;i<count(group());++i)if(button(i).contains(x,y))return first(group())+i;return -1;}
};
struct DiagnosisLayout {
 int width,height;bool expanded;
 constexpr int top() const noexcept{return expanded?153:382;}
 constexpr int line() const noexcept{return top()+57;}
 constexpr GuiRect toggle() const noexcept{return {width-178,top()+5,140,30};}
 constexpr GuiRect search() const noexcept{return {width-410,top()+5,134,30};}
 constexpr GuiRect find() const noexcept{return {width-268,top()+5,82,30};}
 constexpr GuiRect previous() const noexcept{return {38,height-120,108,30};}
 constexpr GuiRect next() const noexcept{return {154,height-120,108,30};}
 constexpr GuiRect pdf() const noexcept{return {width-146,height-120,108,30};}
 constexpr int rows() const noexcept{const int n=(height-136-line())/19+1;return n<1?1:n>60?60:n;}
};
struct BackupGrid {
 int width;
 constexpr GuiRect button(int i) const noexcept{const int w=(width-92)/3;return {38+(i%3)*(w+8),418+(i/3)*38,w,30};}
 constexpr int hit(int x,int y)const noexcept{for(int i=0;i<9;++i)if(button(i).contains(x,y))return i;return -1;}
};
constexpr int homeScanRows(int height) noexcept{const int n=(height-138-260)/19+1;return n<1?1:n>60?60:n;}
constexpr int metricColumns(int content) noexcept{return content>=840?4:2;}
constexpr int metricsBottom(int content) noexcept{return 153+4/metricColumns(content)*88;}
// Reserve a timeline only when at least five detail rows can still fit.
constexpr int performanceHistoryHeight(int content,int height) noexcept{return content>=840&&height-metricsBottom(content)-135-64>=5*27+144?144:0;}
constexpr int performanceRows(int content,int height) noexcept{const int rows=(height-135-metricsBottom(content)-64-performanceHistoryHeight(content,height))/27;return rows<1?1:rows>12?12:rows;}
constexpr std::size_t lastPage(std::size_t count,std::size_t rows) noexcept{return count&&rows?(count-1)/rows:0;}
// Shared draw/hit geometry. Grouped actions stay fully visible at 700x620.
inline constexpr std::array<std::array<int,8>,5> toolGroups{{
 {{0,1,2,11,12,13,6,10}},{{3,4,5,18,19,20,-1,-1}},{{7,8,9,14,15,16,17,-1}},{{21,22,23,24,25,26,27,28}},{{29,30,31,32,33,34,35,-1}}
}};
struct ToolGrid {
 int width,group;
 constexpr int columns()const noexcept{return width>=900?3:2;}
 constexpr GuiRect tab(int i)const noexcept{const int w=(width-108)/5;return {38+i*(w+8),188,w,30};}
 constexpr GuiRect tile(int i)const noexcept{const int n=columns(),w=(width-76-(n-1)*8)/n;return {38+(i%n)*(w+8),226+(i/n)*54,w,48};}
 constexpr int count()const noexcept{return group==0||group==3?8:(group==2||group==4)?7:6;}
 constexpr int end()const noexcept{return 226+((count()+columns()-1)/columns())*54;}
 constexpr int hit(int x,int y)const noexcept{if(group<0||group>=5)return -1;for(int i=0;i<count();++i)if(tile(i).contains(x,y))return toolGroups[group][i];return -1;}
};
// Shared Technology Manager drawing and activation geometry.
struct TechnologyManagerLayout {
 int width,height;
 constexpr GuiRect choice(int i)const noexcept {const int w=(width-80)/3;return {28+(i%3)*(w+12),104+(i/3)*38,w,30};}
 constexpr GuiRect details()const noexcept {return {20,390,width-40,height-450};}
 constexpr GuiRect action(int i)const noexcept {const int w=(width-80)/4;return {28+i*(w+8),height-40,w,30};}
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
 constexpr GuiRect pdf()const noexcept{return {125,447,108,30};}
 constexpr GuiRect button(int i)const noexcept{const int w=(width-108)/4;return {38+i*(w+8),344,w,30};}
 constexpr int hit(int x,int y)const noexcept{for(int i=0;i<4;++i)if(button(i).contains(x,y))return i;return -1;}
};
constexpr int toolOutputRows(int width,int height,int group) noexcept{const int rows=(height-84-(ToolGrid{width,group}.end()+59))/19+1;return rows<1?1:rows>16?16:rows;}
inline constexpr std::array<GuiPage,4> quickPages{{GuiPage::Startup,GuiPage::Services,GuiPage::Storage,GuiPage::Reports}};
constexpr GuiRect quickTile(int width,int i)noexcept{const int w=(width-76-3*8)/4;return {38+i*(w+8),metricsBottom(width)+162,w,44};}
constexpr bool showQuickTools(int width,int height)noexcept{return height-metricsBottom(width)>=320;}
// Responsive maintenance workspace: geometry is shared by drawing and input.
struct MaintenanceLayout {
 int width,height;
 constexpr bool wide()const noexcept{return width>=1120;}
 constexpr int bottom()const noexcept{return height-84;}
 constexpr int available()const noexcept{return bottom()-270;}
 constexpr GuiRect services()const noexcept{return {24,270,wide()?(width-60)*46/100:width-48,wide()?available():available()*57/100};}
 constexpr GuiRect output()const noexcept{const auto t=services();return wide()?GuiRect{t.x+t.w+12,270,width-24-(t.x+t.w+12),available()}:GuiRect{24,t.y+t.h+12,width-48,available()-t.h-12};}
 constexpr int rows()const noexcept{const int n=(services().h-100)/28;return n<1?1:n>22?22:n;}
 constexpr GuiRect row(int i)const noexcept{const auto t=services();return {t.x+10,t.y+45+i*28,t.w-20,28};}
 constexpr GuiRect action(int i)const noexcept{const auto t=services();const int w=(t.w-28-4*6)/5;return {t.x+14+i*(w+6),t.y+t.h-38,w,30};}
 constexpr GuiRect consoleAction(int i)const noexcept{const auto t=output();const int w=(t.w-28-2*8)/3;return {t.x+14+i*(w+8),t.y+t.h-38,w,30};}
 constexpr int outputRows()const noexcept{const int n=(output().h-88)/19+1;return n<1?1:n>60?60:n;}
};
constexpr int networkOutputRows(int height)noexcept{const int n=(height-84-500)/19+1;return n<1?1:n>60?60:n;}
constexpr int desktopReportRows(int height)noexcept{const int n=(height-84-500)/19+1;return n<1?1:n>60?60:n;}
struct WorkspaceTable {
 int height,top;
 static constexpr int rowHeight=28;
 constexpr int footer()const noexcept{return height-158;}
 constexpr int rows()const noexcept{const int n=(footer()-top-8)/rowHeight;return n<1?1:n>36?36:n;}
 constexpr int end()const noexcept{return top+rows()*rowHeight;}
};
struct GuiLayout {
 int sidebar{},content{};
 explicit constexpr GuiLayout(int width):sidebar(width>=1100?228:width>=700?52:0),content(width-sidebar){}
 constexpr bool expanded()const noexcept{return sidebar>=200;}
 constexpr int navY(std::size_t i)const noexcept{return 83+static_cast<int>(i)*39+(i>=4?20:0)+(i>=8?20:0);}
 constexpr std::optional<GuiPage> navHit(int x,int y)const noexcept{if(!sidebar)return {};for(std::size_t i=0;i<guiPages.size();++i)if(GuiRect{8,navY(i),sidebar-16,36}.contains(x,y))return guiPages[i].page;return {};}
};
}
