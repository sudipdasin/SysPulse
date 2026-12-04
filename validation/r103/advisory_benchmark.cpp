// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/intelligent_diagnosis.hpp"
#include <array>
#include <chrono>
#include <iostream>
#include <random>
#include <string>
#include <vector>
#include <algorithm>
using namespace syspulse::native;
int main(){std::mt19937 rng(103);std::vector<std::pair<std::string,AnonymousPanel>> cases; const char* labels[]={"Storage safety: ","Root capacity: ","System services: ","Packages: ","CPU/RAM: ","Cooling: ","Graphics: "};const char* states[]={"HOLD","REVIEW","UNKNOWN","NO FLAG IN SAMPLE"};for(unsigned i=0;i<4096;i++){std::string report;AnonymousPanel panel;for(unsigned j=0;j<7;j++)report+=std::string(labels[j])+states[rng()%4]+"\n";for(auto& p:panel){if(rng()%4==0)continue;std::set<unsigned> ids;for(unsigned j=0;j<7;j++)if(rng()%2)ids.insert(j);p=std::move(ids);}cases.emplace_back(std::move(report),std::move(panel));}for(const auto& c:cases){auto p=buildAdvisoryPlan(c.first,c.second);std::cout<<p.accepted;for(const auto& x:p.checks)std::cout<<':'<<x.id<<','<<x.support<<','<<x.localPriority;std::cout<<'\n';}std::vector<double> ms;unsigned long long checksum=0;for(int r=0;r<5;r++){auto begin=std::chrono::steady_clock::now();for(int n=0;n<10;n++)for(const auto& c:cases){auto p=buildAdvisoryPlan(c.first,c.second);checksum+=p.accepted+p.checks.size();}ms.push_back(std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count());}std::sort(ms.begin(),ms.end());std::cerr<<"median_ms="<<ms[2]<<" checksum="<<checksum<<" calls_per_trial=40960\n";}
