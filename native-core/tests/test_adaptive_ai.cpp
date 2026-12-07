// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/adaptive_ai.hpp"
#include <json-c/json.h>
#include <iostream>
#include <atomic>
#include <cstdlib>
#include <algorithm>
using namespace syspulse::native;
using namespace syspulse::native::adaptive;
namespace {
#include "adaptive_ai_expected.inc"
unsigned count=0;
void check(bool b,const char* label){++count;if(!b){std::cerr<<"FAILED: "<<label<<"\n";std::exit(1);}}
std::string response(std::string model,std::string content,std::string finish="stop"){auto* o=json_object_new_object();json_object_object_add(o,"model",json_object_new_string(model.c_str()));auto* choices=json_object_new_array();auto* c=json_object_new_object();auto* m=json_object_new_object();json_object_object_add(m,"content",json_object_new_string(content.c_str()));json_object_object_add(c,"message",m);json_object_object_add(c,"finish_reason",json_object_new_string(finish.c_str()));json_object_array_add(choices,c);json_object_object_add(o,"choices",choices);std::string r=json_object_to_json_string_ext(o,JSON_C_TO_STRING_PLAIN);json_object_put(o);return r;}
constexpr std::int64_t Day=86400;
const std::string report="Storage safety: HOLD\nRoot capacity: NO FLAG IN SAMPLE\nSystem services: UNKNOWN\nPackages: REVIEW\nCPU/RAM: NO FLAG IN SAMPLE\nCooling: UNKNOWN\nGraphics: NO FLAG IN SAMPLE\n";
Route route(unsigned p,std::string m,std::string a={}){Route r;r.provider=p;r.model=std::move(m);r.actual=std::move(a);return r;}
Route ready(unsigned p,std::string m,std::string a,std::int64_t now,unsigned latency){auto r=route(p,std::move(m),std::move(a));r.rounds=2;r.firstDay=now/Day-1;r.qualifiedAt=now-1;r.lastTest=now-1;r.latencyMs=latency;return r;}
}
int main(){
 check(discover(2,R"({"data":[{"id":"x:free","pricing":{"prompt":"0","completion":"0.000"}},{"id":"paid:free","pricing":{"prompt":"0","completion":"0.01"}},{"id":"not-free","pricing":{"prompt":"0","completion":"0"}},{"id":"bad:free","pricing":{"prompt":false,"completion":0}}]})")==std::vector<std::string>{"x:free"},"zero price gate");
 check(discover(2,R"({"data":[],"data":[{"id":"x:free"}]})").empty(),"duplicate catalogue keys");
 check(discover(4,R"({"data":[{"id":"blue/DeepSeek-V4.1-Flash","allow_anonymous":true},{"id":"paid","allow_anonymous":false},{"id":"uncensored","allow_anonymous":true}]})")==std::vector<std::string>{"blue/DeepSeek-V4.1-Flash"},"anonymous and safety filter");
 check(discover(0,R"({"data":[{"id":"koboldcpp/Llama-3.2-3B-Instruct-Q4_K_M","supported_parameters":["response_format"]},{"id":"Llama-3.2-Instruct","supported_parameters":[]}]})").size()==1,"Horde capability filter");
 auto horde=discover(0,R"({"data":[{"id":"Qwen/Qwen3.8-Flash-Next","supported_parameters":["response_format"]},{"id":"koboldcpp/Llama-3.2-3B-Instruct-Q4_K_M","supported_parameters":["response_format"]},{"id":"Qwen/unknown","supported_parameters":["response_format"]}]})");
 check(horde.size()==2&&horde.front()=="Qwen/Qwen3.8-Flash-Next","observed Qwen route prioritized, unknown route excluded");
 check(discover(0,R"({"data":[{"id":"Qwen/Qwen3.8-Flash-Next","supported_parameters":[]}]})").empty(),"Qwen requires declared structured response capability");
 auto q=route(0,"Qwen/Qwen3.8-Flash-Next");check(qualify(q,response(q.model,expected[0])).has_value(),"Qwen native qualification admitted");check(!qualify(q,response("Qwen/other",expected[0])),"Qwen model drift rejected");
 auto r=route(2,"x:free");
 for(unsigned i=0;i<24;++i){r.progress=i;check(!qualificationRequest(r).empty(),"all native benchmark requests");check(qualify(r,response("x:free",expected[i]))==std::optional<std::string>("x:free"),"all 24 benchmark answers");check(!qualify(r,response("y:free",expected[i])),"all 24 identity mismatch");check(!qualify(r,response("x:free",expected[i],"length")),"all 24 incomplete outputs");}
 check(advisory(r,response("x:free","```json\n{\"checks\":[0,3]}\n```"),report).has_value(),"strict fence normalization");
 check(!advisory(r,response("x:free","extra ```json\n{\"checks\":[0,3]}\n```"),report),"reject prose wrapper");
 check(!advisory(r,response("x:free","{\"checks\":[0,3],\"checks\":[0,3]}"),report),"duplicate response key");
 check(!advisory(r,response("x:free","{\"checks\":[0,3],\"\\u0063hecks\":[0,3]}"),report),"escaped duplicate key");
 for(auto s:{"{\"checks\":[0]}","{\"checks\":[0,1,3]}","{\"checks\":[0,3,3]}","{\"checks\":[true,3]}","{\"checks\":[0,7,3]}","{\"checks\":[0,3],\"command\":\"x\"}"})check(!advisory(r,response("x:free",s),report),"reject unsafe/malformed advisory");
 auto jar=route(3,"auto/free","nvidia/nemotron-3.5-bolt");check(!advisory(jar,response("glm-4-flash",expected[0]),report),"router drift");
 auto beaver=route(4,"blue/DeepSeek-V4.1-Flash");check(advisory(beaver,response("DeepSeek-V4.1-Flash",expected[0]),report).has_value(),"exact reviewed alias");check(!advisory(beaver,response("unknown/DeepSeek-V4.1-Flash",expected[0]),report),"no generic suffix aliases");
 State s;std::int64_t now=20000*Day; s.next.fill(now+20*Day);s.next[1]=0;s.catalogAt[1]=now;s.routes.push_back(route(1,"Olala-v1.0-mini-7A1B"));unsigned calls=0,persist=0;
 auto save=[&](const State& v){++persist;auto a=serialize(v);check(a&&deserialize(*a).has_value(),"durable roundtrip");return true;};
 auto find=[&]()->Route&{return *std::find_if(s.routes.begin(),s.routes.end(),[](auto& x){return x.provider==1;});};
 auto tx=[&](unsigned p,bool post,std::string_view body){++calls; if(p!=1||!post||body.empty())return Reply{0,{},"unexpected",1,0};return Reply{200,response("Olala-v1.0-mini-7A1B",expected[find().progress]),{},50,0};};
 for(unsigned i=0;i<24;++i){auto c=cycle(s,now,report,tx,save);check(!c.votes[0]&&calls==i+1,"synthetic only before qualification");now+=60;}
 check(find().rounds==1&&find().progress==0,"first full round");auto before=calls;cycle(s,now,report,tx,save);check(calls==before,"different UTC day enforced");now=20001*Day;
 for(unsigned i=0;i<24;++i){auto c=cycle(s,now,report,tx,save);check(!c.votes[0]&&calls==before+i+1,"second full qualification");now+=60;}
 check(find().rounds==2&&ranked(s,now).size()==1,"automatic qualification");
 auto c=cycle(s,now,report,[&](unsigned,bool,std::string_view b){check(b.find("Storage safety:")==b.npos,"raw report not transmitted");return Reply{200,response("Olala-v1.0-mini-7A1B",expected[0]),{},30,0};},save);check(c.votes[0]&&c.names[0].find("OVHcloud")!=std::string::npos,"qualified real diagnosis");
 now+=60;c=cycle(s,now,report,[](unsigned,bool,std::string_view){return Reply{200,response("changed",expected[0]),{},30,0};},save);check(!c.votes[0]&&find().rounds==0&&find().blockedUntil>now,"live drift demotes");
 State quota;quota.next.fill(now+Day);quota.next[1]=0;quota.catalogAt[1]=now;quota.routes.push_back(route(1,"Olala-v1.0-mini-7A1B"));cycle(quota,now,{},[](unsigned,bool,std::string_view){return Reply{429,{},"",1,7200};},save,true);check(quota.next[1]==now+7200,"Retry-After respected");unsigned prohibited=0;cycle(quota,now+60,{},[&](unsigned,bool,std::string_view){++prohibited;return Reply{};},save,true);check(!prohibited,"no quota retry");
 State denied;cycle(denied,now,{},[&](unsigned,bool,std::string_view){++prohibited;return Reply{};},[](const State&){return false;},true);check(!prohibited,"persistence failure no requests");
 State multi;multi.next.fill(now+Day);multi.catalogAt.fill(now);multi.next[1]=multi.next[2]=0;multi.routes={ready(1,"Olala-v1.0-mini-7A1B","Olala-v1.0-mini-7A1B",now,100),ready(2,"x:free","x:free",now,500)};std::atomic<unsigned> adv{0},syn{0};auto m=cycle(multi,now,report,[&](unsigned p,bool,std::string_view body){if(p==1){++syn;check(body.find("Final read-only diagnostic reviewer")!=body.npos,"separate synthesis request");return Reply{200,response("Olala-v1.0-mini-7A1B",expected[0]),{},100,0};}++adv;return Reply{200,response("x:free",expected[0]),{},500,0};},save);check(adv==1&&syn==1&&m.votes[0]&&m.synthesis,"separate qualified synthesizer");
 multi.next.fill(0);multi.routes.push_back(ready(3,"auto/free","x:free",now,1));auto rank=ranked(multi,now);check(rank.size()==2,"same model not counted twice");
 // Owner-observed cooldown and selection regressions. All use deterministic transport fixtures.
 State focus;focus.next.fill(now+Day);focus.next[4]=0;focus.catalogAt[4]=now;focus.routes={route(4,"blue/DeepSeek-V4.1-Flash"),route(4,"Cgg507/cydonia-24b")};
 auto f=cycle(focus,now,{},[&](unsigned p,bool post,std::string_view b){check(p==4&&post&&b.find("blue/DeepSeek-V4.1-Flash")!=b.npos,"catalog preference preserved");return Reply{200,response("DeepSeek-V4.1-Flash",expected[0]),{},100,0};},save,true);
 check(focus.routes[0].progress==1&&focus.routes[1].progress==0,"preferred route starts");
 f=cycle(focus,now+120,{},[&](unsigned,bool,std::string_view b){check(b.find("blue/DeepSeek-V4.1-Flash")!=b.npos,"successful route prioritized");return Reply{429,{},"",1,2176483};},save,true);
 check(focus.routes[0].progress==1&&focus.next[4]==now+120+2176483,"long cooldown preserves progress and provider delay");check(f.log.find("provider Retry-After: 2176483 seconds (25d")!=f.log.npos,"long cooldown source visible");
 check(f.log.find("No eligible qualified AI route")!=f.log.npos,"no route explained");
 focus.next[4]=0;focus.catalogAt[4]=now+240;
 f=cycle(focus,now+240,{},[](unsigned,bool,std::string_view){return Reply{200,response("unapproved/model",expected[1]),{},1,0};},save,true);
 check(f.log.find("benchmark case 2 rejected: model identity mismatch")!=f.log.npos,"model drift reason logged");check(focus.routes[0].progress==0&&focus.routes[0].blockedUntil==now+240+Day,"model drift invalidates qualification");
 f=cycle(focus,now+360,{},[](unsigned,bool,std::string_view){return Reply{200,response("Cgg507/cydonia-24b",expected[0]),{},1,0};},save,true);
 check(focus.routes[1].progress==1,"alternative advances while first quarantined");
 check(!deserialize("{\"version\":1}"),"malformed state refused");check(!deserialize("{\"version\":1,\"version\":1}"),"duplicate state rejected");
 std::cout<<count<<" adaptive AI assertions passed\n";return 0;
}
