// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/intelligent_diagnosis.hpp"
#include "syspulse/native/archive_admission.hpp"
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
using namespace syspulse::native;
unsigned count{};
void ck(bool ok,int line){++count;if(!ok){std::cerr<<"failed at "<<line<<" check "<<count<<'\n';std::exit(1);}}
#define CHECK(...) ck((__VA_ARGS__),__LINE__)
int main(){
    const std::string report="Storage safety: HOLD - protect data\nRoot capacity: NO FLAG IN SAMPLE\nSystem services: REVIEW\nPackages: REVIEW\nCPU/RAM: UNKNOWN\nCooling: NO FLAG IN SAMPLE\nGraphics: NO FLAG IN SAMPLE\nKernel: UNKNOWN; authentication/security: REVIEW; application crash: UNKNOWN\nPRIVATE-MACHINE-DETAIL\n";
    const auto native=localExpertReport(report);
    CHECK(native.find("Five native specialist summaries")!=native.npos);
    CHECK(native.find("Priority Review storage integrity")<native.find("Priority Inspect failed service"));
    CHECK(native.find("Security evidence requires separate read-only review")!=native.npos);
    CHECK(native.find("PRIVATE-MACHINE-DETAIL")==native.npos);
    CHECK(native.find("Unknown indicators require further evidence")!=native.npos);
    CHECK(native.find("Priority Measure memory")==native.npos);
    CHECK(admitLocalPriorityOrder(report,R"({"order":[0,3,2]})")==std::vector<unsigned>({0,3,2}));
    for(const auto* bad:{R"({"order":[3,0,2]})",R"({"order":[0,3]})",R"({"order":[0,3,2,4]})",R"({"order":[0,2,2]})",R"({"order":[0,2,"3"]})",R"({"order":[0,2,3],"commands":["bad"]})",R"({"order":[0,2,3],"order":[0,3,2]})",R"({"order":[0,2,3]} trailing)",R"({"order":[0,2,3.0]})",R"({"order":[0,2,3,7]})"})CHECK(!admitLocalPriorityOrder(report,bad));
    unsigned calls=0;
    auto accepted=localExpertReport(report,[&](std::string_view prompt)->std::optional<std::string>{++calls;CHECK(prompt.find("PRIVATE-MACHINE-DETAIL")==prompt.npos);CHECK(prompt.find("storage hold")!=prompt.npos);return R"({"order":[0,3,2]})";});
    CHECK(calls==1);CHECK(accepted.find("experimental local model priority ordering accepted")!=accepted.npos);CHECK(accepted.find("Priority Inspect package consistency")<accepted.find("Priority Inspect failed service"));
    auto rejected=localExpertReport(report,[](std::string_view)->std::optional<std::string>{return R"({"order":[3,2]})";});
    CHECK(rejected.find("native priority ordering retained")!=rejected.npos);CHECK(rejected.find("Priority Review storage integrity")!=rejected.npos);
    auto thrown=localExpertReport(report,[](std::string_view)->std::optional<std::string>{throw std::runtime_error("fixture");});CHECK(thrown.find("failed; native priority ordering retained")!=thrown.npos);
    auto never=[&](std::string_view)->std::optional<std::string>{++calls;return std::nullopt;};
    CHECK(localExpertReport("",never).find("evidence unavailable")!=native.npos);
    CHECK(localExpertReport("Storage safety: HOLD\n",never).find("fewer than two mandatory checks")!=native.npos);
    CHECK(localExpertReport("CPU/RAM: NO FLAG IN SAMPLE\n",never).find("unknown evidence is not proof of health")!=native.npos);CHECK(calls==1);
    // All 4^7 evidence combinations: admission exactly matches native mandatory set,
    // with storage holds ordered first. Removing or adding any ID must fail.
    const char* keys[]={"Storage safety: ","Root capacity: ","System services: ","Packages: ","CPU/RAM: ","Cooling: ","Graphics: "};
    const char* states[]={"HOLD","REVIEW","UNKNOWN","NO FLAG IN SAMPLE"};
    auto wire=[](const std::vector<unsigned>& v){std::string s="{\"order\":[";for(auto i:v){if(s.back()!='[')s+=',';s+=std::to_string(i);}return s+"]}";};
    for(unsigned mask=0;mask<16384;++mask){std::string r;std::vector<unsigned> h,f;for(unsigned i=0;i<7;++i){auto s=(mask>>(2*i))&3;r+=std::string(keys[i])+states[s]+"\n";if(s==0)h.push_back(i);if(s==1)f.push_back(i);}h.insert(h.end(),f.begin(),f.end());CHECK(admitLocalPriorityOrder(r,wire(h))==h);if(!h.empty()){h.pop_back();CHECK(!admitLocalPriorityOrder(r,wire(h)));}else{h.push_back(0);CHECK(!admitLocalPriorityOrder(r,wire(h)));}}
    CHECK(!captureLocalPriorityReview(""));CHECK(!captureLocalPriorityReview(std::string(2049,'a')));CHECK(!localModelReadiness().empty());
    std::cout<<count<<" native hybrid assertions passed\n";
}
