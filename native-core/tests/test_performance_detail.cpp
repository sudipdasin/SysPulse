// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/performance_detail.hpp"
#include <cstdlib>
#include <iostream>
#include <limits>
using namespace syspulse::native;
int main(){unsigned checks=0;auto check=[&](bool ok){++checks;if(!ok){std::cerr<<"Performance assertion "<<checks<<" failed\n";std::exit(1);}};
 for(int w=700;w<=2560;w+=5)for(int h=620;h<=1440;h+=10){const int content=GuiLayout(w).content;DetailLayout l{content,h};check(l.graphHeight()>=80&&l.statWidth()>=150);TaskColumns tc{content};check(tc.processWidth()>=200);check(tc.stateX()+62<=(tc.showParent()?tc.parentX():tc.cpuX()));check(tc.cpuX()+95<=tc.rssX());check(tc.showParent()==(content>=850));for(auto sort:{TaskSort::Pid,TaskSort::Name,TaskSort::Cpu,TaskSort::Memory}){auto header=tc.header(sort);check(header.x+header.w<=content-30);check(tc.sortHit(header.x+1,header.y+1)==sort);}check(l.top()+l.graphHeight()+56<h-135);for(int i=0;i<4;++i){auto r=metricCard(content,i);auto view=static_cast<PerformanceView>(i+1);check(r.x+r.w<=content-24&&r.y+r.h<=l.top());check(metricHit(content,r.x+r.w/2,r.y+r.h/2,PerformanceView::Summary)==view);check(metricHit(content,r.x,r.y,view)==PerformanceView::Summary);}}
 auto start=Sample::Clock::now();using namespace std::chrono;
 check(deviceSampleDue(false,start,start,5));
 check(!deviceSampleDue(true,start+milliseconds(4999),start,5));
 check(deviceSampleDue(true,start+seconds(5),start,5));
 check(!deviceSampleDue(true,start+seconds(1),start,1));
 check(deviceSampleDue(true,start+seconds(2),start,1));
 TransferHistory history;DeviceSample s; s.counters.push_back({DeviceKind::Disk,"sda","1",0,0});std::vector<DeviceRate> rates{{DeviceKind::Disk,"sda",1024,2048}};
 for(int i=0;i<130;++i){history.sample(s,rates);}
 auto p=history.get(DeviceKind::Disk,"sda");check(p&&p->size()==120&&transferScale(*p)==2048);
 s.counters[0].identity="2";history.sample(s,rates);p=history.get(DeviceKind::Disk,"sda");check(p&&p->size()==1);history.sample(s,{});check(!history.get(DeviceKind::Disk,"sda"));rates[0].readBytesPerSecond=std::numeric_limits<double>::quiet_NaN();history.sample(s,rates);check(!history.get(DeviceKind::Disk,"sda"));rates[0].readBytesPerSecond=1;history.sample(s,rates);check(history.get(DeviceKind::Disk,"sda")!=nullptr);history.clear();check(!history.get(DeviceKind::Disk,"sda"));std::cout<<checks<<" detail geometry and history assertions passed\n";
}
