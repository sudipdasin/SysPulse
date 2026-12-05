// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/repair_review.hpp"
#include "syspulse/native/whole_system.hpp"
#include <atomic>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>
using namespace syspulse::native;
using namespace std::chrono_literals;
static unsigned checks=0;
static void check(bool ok){++checks;if(!ok)throw std::runtime_error("check "+std::to_string(checks));}
static RepairReviewSnapshot wait(RepairReviewSession& s,bool prompt){for(unsigned i=0;i<3000;++i){auto v=s.snapshot();if(prompt?v.waiting:!v.running)return v;std::this_thread::sleep_for(1ms);}throw std::runtime_error("timeout");}
int main(){try{
    std::atomic_int applied{0},restored{0},kept{0};
    auto trial=[&](std::istream& in,std::ostream& out){return runGuardedTrial(in,out,{[]{return true;},[&]{++applied;return true;},[&]{++restored;return true;},[&]{++kept;return true;}});};
    RepairReviewSession s;
    check(s.start(trial));auto first=wait(s,true);check(first.transcript.find("Type APPLY")!=std::string::npos);check(applied==0);check(!s.start(trial));check(!s.submit(first.request+1,"APPLY"));check(!s.submit(first.request,"APPLY\nKEEP"));check(s.submit(first.request,"APPLY"));auto second=wait(s,true);check(second.request!=first.request);check(applied==1);check(!s.submit(first.request,"FAILED"));check(s.submit(second.request,"FAILED"));auto done=wait(s,false);check(done.result==3);check(restored==1&&kept==0);check(done.transcript.find("restored and verified")!=std::string::npos);
    check(s.start(trial));auto next=wait(s,true);check(next.request>second.request);s.cancel();check(!s.submit(next.request,"APPLY"));check(wait(s,false).result==1);check(applied==1);
    check(s.start(trial));first=wait(s,true);check(s.submit(first.request,"APPLY"));second=wait(s,true);s.cancel();done=wait(s,false);check(done.result==1&&done.cancelled);check(applied==2&&restored==1&&kept==0);check(done.transcript.find("Recovery pending")!=std::string::npos);
    check(s.start(trial));first=wait(s,true);check(s.submit(first.request,"WRONG"));check(wait(s,false).result==1);check(applied==2);
    RepairReviewSession shortReview(65536,20ms);check(shortReview.start(trial));auto timed=wait(shortReview,false);check(timed.cancelled&&timed.result==1);check(applied==2);
    RepairReviewSession limited(8);check(limited.start(trial));auto over=wait(limited,false);check(over.overflow&&over.cancelled&&over.result==1);check(applied==2);
    check(s.start([](std::istream& in,std::ostream& out){out<<"bad\x1b";return in.get()==EOF?1:0;}));done=wait(s,false);check(done.overflow&&done.result==1);
    check(s.start([](std::istream& in,std::ostream& out){out<<"invisible \xe2\x80\xae";return in.get()==EOF?1:0;}));done=wait(s,false);check(done.overflow&&done.cancelled&&done.result==1);
    check(s.start([](std::istream& in,std::ostream& out){out<<"visible \xc3";out<<"\xa9\n";return in.get()=='Y'?0:1;}));first=wait(s,true);check(!first.overflow);check(s.submit(first.request,"Y"));check(wait(s,false).result==0);
    std::atomic_bool executing{false},release{false};
    check(s.start([&](std::istream& in,std::ostream& out){out<<"Type APPLY: ";std::string line;if(!std::getline(in,line)||line!="APPLY")return 1;executing=true;while(!release)std::this_thread::sleep_for(1ms);out<<"Current action finished; next review: ";return in.get()==EOF?3:0;}));first=wait(s,true);check(s.submit(first.request,"APPLY"));for(unsigned i=0;i<1000&&!executing;++i)std::this_thread::sleep_for(1ms);const bool started=executing;s.cancel();release=true;check(started);done=wait(s,false);check(done.result==3&&done.cancelled);check(!s.submit(first.request+1,"APPLY"));
    check(s.start([](std::istream&,std::ostream&){throw std::runtime_error("fault");return 0;}));check(wait(s,false).result==1);
    std::atomic_int starts{0}, approvals{0};std::vector<std::thread> callers;
    for(int i=0;i<32;++i)callers.emplace_back([&]{if(s.start([](std::istream& in,std::ostream& out){out<<"Type YES: ";std::string v;return std::getline(in,v)&&v=="YES"?0:1;}))++starts;});
    for(auto& t:callers){t.join();}
    check(starts==1);first=wait(s,true);callers.clear();
    for(int i=0;i<32;++i)callers.emplace_back([&]{if(s.submit(first.request,"YES"))++approvals;});
    for(auto& t:callers){t.join();}
    check(approvals==1);check(wait(s,false).result==0);
    std::cout<<checks<<" native review assertions passed\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
