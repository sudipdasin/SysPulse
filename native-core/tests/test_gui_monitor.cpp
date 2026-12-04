// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/gui_monitor.hpp"
#include <cstdlib>
#include <iostream>
#include <random>
using namespace syspulse::native;
int main(){unsigned n=0;auto check=[&](bool ok){++n;if(!ok){std::cerr<<"failed "<<n<<'\n';std::exit(1);}};std::vector<MonitorGeometry> monitors{{0,0,1920,1080,510,287,true},{1920,0,2560,1440,340,191,false}};
 auto a=chooseMonitor(monitors,20,20,1000,700,125);check(a&&a->scale==100&&a->w==1880);auto b=chooseMonitor(monitors,2000,20,1000,700,100);check(b&&b->scale==200&&b->w==2520);monitors.push_back({0,0,4480,1440,1185,381,false,true});auto tie=chooseMonitor(monitors,1420,10,1000,700,150);check(tie&&tie->scale==100);check(!chooseMonitor(monitors,-5000,-5000,700,620,100));check(!chooseMonitor(monitors,0,0,0,0,100));monitors[1].mmW=0;b=chooseMonitor(monitors,2000,20,1000,700,125);check(b&&b->scale==125);monitors.resize(1);a=chooseMonitor(monitors,20,20,1000,700,175);check(a&&a->scale==175);
 std::mt19937 rng(28);for(int i=0;i<30000;++i){std::vector<MonitorGeometry> m{{int(rng()%8000)-4000,int(rng()%8000)-4000,int(rng()%4000),int(rng()%3000),int(rng()%2000),int(rng()%2000),true},{0,0,1920,1080,510,287,false}};auto c=chooseMonitor(m,int(rng()%4000)-2000,int(rng()%4000)-2000,1366,760,100);if(c){check(c->w>=700&&c->h>=620);check(c->scale>=100&&c->scale<=200&&c->scale%25==0);}}
 std::cout<<n<<" monitor geometry and DPI assertions passed\n";
}
