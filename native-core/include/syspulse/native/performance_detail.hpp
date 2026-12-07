// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "syspulse/native/gui_layout.hpp"
#include "syspulse/native/device_rates.hpp"
#include "syspulse/native/task_view.hpp"
#include <algorithm>
#include <cmath>
#include <deque>
#include <map>
namespace syspulse::native {
enum class PerformanceView { Summary, Cpu, Memory, Disk, Network };
constexpr GuiRect metricCard(int width,int i) noexcept {
 const int columns=metricColumns(width),w=(width-48-(columns-1)*12)/columns;
 return {24+i%columns*(w+12),153+i/columns*88,w,76};
}
constexpr PerformanceView metricHit(int width,int x,int y,PerformanceView current) noexcept {
 for(int i=0;i<4;++i)if(metricCard(width,i).contains(x,y)){
  const auto view=static_cast<PerformanceView>(i+1);return current==view?PerformanceView::Summary:view;
 }return current;
}
struct DetailLayout {
 int width,height;
 constexpr int top()const noexcept{return metricsBottom(width);}
 constexpr int panelHeight()const noexcept{return height-top()-80;}
 constexpr int graphWidth()const noexcept{return (width-96)*3/5;}
 constexpr int statX()const noexcept{return 38+graphWidth()+16;}
 constexpr int statWidth()const noexcept{return width-statX()-38;}
 constexpr int graphHeight()const noexcept{return panelHeight()-125;}
 constexpr int rows()const noexcept{return std::max(1,std::min(12,(panelHeight()-120)/24));}
};
struct TaskColumns {
 int width;
 constexpr bool showParent()const noexcept{return width>=850;}
 constexpr int rssX()const noexcept{return width-122;}
 constexpr int cpuX()const noexcept{return rssX()-96;}
 constexpr int parentX()const noexcept{return cpuX()-78;}
 constexpr int stateX()const noexcept{return (showParent()?parentX():cpuX())-62;}
 constexpr int processWidth()const noexcept{return stateX()-110;}
 constexpr GuiRect header(TaskSort sort)const noexcept{
  switch(sort){case TaskSort::Pid:return {30,199,72,25};case TaskSort::Name:return {102,199,stateX()-106,25};case TaskSort::Cpu:return {cpuX()-3,199,94,25};case TaskSort::Memory:return {rssX()-3,199,92,25};default:return {};}
 }
 constexpr std::optional<TaskSort> sortHit(int x,int y)const noexcept{
  for(auto sort:{TaskSort::Pid,TaskSort::Name,TaskSort::Cpu,TaskSort::Memory})if(header(sort).contains(x,y))return sort;
  return {};
 }
};
// Anchor the cadence to launch, not completion: completion jitter must not
// turn a five-second device interval into ten seconds.
inline bool deviceSampleDue(bool hasBaseline,Sample::Clock::time_point now,Sample::Clock::time_point lastLaunch,int intervalSeconds) noexcept {
 return !hasBaseline||now-lastLaunch>=std::chrono::seconds(std::max(2,intervalSeconds));
}
struct TransferPoint {double read{},write{};};
class TransferHistory {
 using Key=std::pair<DeviceKind,std::string>;
 struct Series {std::string identity;std::deque<TransferPoint> values;};
 std::map<Key,Series> series_;
public:
 void clear(){series_.clear();}
 void sample(const DeviceSample& current,const std::vector<DeviceRate>& rates){
  std::map<Key,Series> next;
  for(const auto& r:rates){if(next.size()>=64)break;if(!std::isfinite(r.readBytesPerSecond)||!std::isfinite(r.writeBytesPerSecond)||r.readBytesPerSecond<0||r.writeBytesPerSecond<0)continue;
   const auto id=std::find_if(current.counters.begin(),current.counters.end(),[&](const DeviceCounter& c){return c.kind==r.kind&&c.name==r.name;});if(id==current.counters.end()||id->identity.empty())continue;
   const Key k{r.kind,r.name};if(next.count(k))continue;auto old=series_.find(k);Series s;if(old!=series_.end()&&old->second.identity==id->identity)s=std::move(old->second);s.identity=id->identity;s.values.push_back({r.readBytesPerSecond,r.writeBytesPerSecond});if(s.values.size()>120)s.values.pop_front();next.emplace(k,std::move(s));
  }series_=std::move(next);
 }
 const std::deque<TransferPoint>* get(DeviceKind kind,const std::string& name)const {const auto it=series_.find({kind,name});return it==series_.end()?nullptr:&it->second.values;}
};
inline double transferScale(const std::deque<TransferPoint>& values) noexcept {
 double peak=1024;for(const auto& p:values)if(std::isfinite(p.read)&&std::isfinite(p.write))peak=std::max({peak,p.read,p.write});return peak;
}
}
