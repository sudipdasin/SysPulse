#include "syspulse/native/xfce_audit.hpp"
// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/intelligent_diagnosis.hpp"
#include <iostream>
#include <cstdlib>
#include <random>
#include <sstream>
#include <stdexcept>
using namespace syspulse::native;
unsigned n{};
void checkAt(bool b,int line){++n;if(!b){std::cerr<<"failed assertion "<<n<<" at line "<<line<<'\n';std::exit(1);}}
#define check(...) checkAt((__VA_ARGS__),__LINE__)
int main(){
    using State=DesktopEntryEvidence::State;
    check(desktopEntryEvidence("[Desktop Entry]\nType=Application\nHidden=true\n").state==State::Excluded);
    check(desktopEntryEvidence("[Desktop Entry]\nType=Application\nOnlyShowIn=GNOME;\nExec=app\n").state==State::Excluded);
    check(desktopEntryEvidence("[Desktop Entry]\nType=Application\nNotShowIn=XFCE;\nExec=app\n").state==State::Excluded);
    check(desktopEntryEvidence("[Desktop Entry]\nType=Application\nOnlyShowIn=XFCE;\nTryExec=/usr/bin/foo\nExec=foo %U\n").executable=="foo");
    check(desktopEntryEvidence("[Desktop Entry]\nType=Application\nDBusActivatable=true\n").state==State::BusActivated);
    check(desktopEntryEvidence("[Desktop Entry]\nType=Application\nExec=\"/opt/My App/run\" --flag\n").executable=="/opt/My App/run");
    check(desktopEntryEvidence("[Desktop Entry]\nType=Application\nExec=foo\nExec=bar\n").state==State::Unknown);
    check(desktopEntryEvidence("[Desktop Entry]\nType=Application\nExec=../foo\n").state==State::Unknown);
    check(desktopEntryEvidence("[Desktop Entry]\nType=Application\nExec=$HOME/foo\n").state==State::Unknown);
    check(desktopEntryEvidence("[Desktop Entry]\nType=Application\nOnlyShowIn=XFCE;\nNotShowIn=XFCE;\nExec=foo\n").state==State::Unknown);
    check(desktopEntryEvidence("[Desktop Entry]\nType=Application\nExec=foo\n[Desktop Action Foo]\nExec=bar\n").executable=="foo");
    check(xfceIdArray("Value is an array with 2 items:\n\n1\n2\n")==std::vector<unsigned>({1,2}));
    check(xfceIdArray("7\n")==std::vector<unsigned>({7}));
    check(!xfceIdArray("Value is an array with 2 items:\n1\n1\n"));
    check(!xfceIdArray("Value is an array with 2 items:\n1\n"));
    check(!xfceIdArray("1\n2\n"));
    check(!xfceIdArray("0\n"));
    check(xfceModuleName("pulseaudio-plugin")&&!xfceModuleName("../evil")&&!xfceModuleName("foo.so"));

    auto cfg=xfcePropertyEvidence("/panels\n/panels/panel-1/plugin-ids\n/panels/panel-1/size\n/panels/panel-2/plugin-ids\n");
    check(cfg.complete&&cfg.paths==4&&cfg.panelRoot&&cfg.panelPluginLists==2);
    cfg=xfcePropertyEvidence("/panels/panel-1/plugin-ids\n/panels/panel-1/plugin-ids\n");check(!cfg.complete&&cfg.panelPluginLists==1);
    cfg=xfcePropertyEvidence("/panels/panel-xyz/plugin-ids\n/panels/panel-1/plugin-ids/extra\n");check(cfg.complete&&cfg.panelPluginLists==0);
    cfg=xfcePropertyEvidence("bad path\n/panels\n");check(!cfg.complete&&cfg.panelRoot);
    check(!xfcePropertyEvidence(std::string(65537,'x')).complete);
    check(!xfcePropertyEvidence(std::string("/a\0/b",5)).complete);
    check(xfcePropertyEvidence("").complete&&xfcePropertyEvidence("").paths==0);
    auto ses=xfceSessionSignals("xfce4-panel: error loading plugin\nxfwm4: running\nUnrelated error\nxfsettingsd WARNING\n");
    check(ses.lines==4&&ses.componentWarnings==2&&!ses.partial);
    check(xfceSessionSignals(std::string(131073,'x')).partial);
    check(xfceSessionSignals(std::string(4097,'x')).partial);
    check(xfceBusReply("b true\n")==true);check(xfceBusReply("b false\n")==false);check(!xfceBusReply("true"));check(!xfceBusReply("b true\nb false"));

    check(pointerInteger("400\n")==400);check(pointerInteger(" 8 ")==8);check(pointerInteger("0")==0);
    for(auto s:{"","-1","8, 1","8junk","9999999999","1\n2","+8","hello"})check(!pointerInteger(s));
    auto d=pointerDevices("Virtual core XTEST pointer id=4 [slave  pointer (2)]\nPrivate Mouse id=10 [slave  pointer (2)]\nPrivate Touchpad id=12 [slave  pointer (2)]\nKeyboard id=13 [slave keyboard (3)]\nDuplicate id=10 [slave  pointer (2)]\nInvalid id=999999999 [slave  pointer (2)]\n");check(d.size()==2);check(d[0].id==10&&!d[0].touchpad);check(d[1].id==12&&d[1].touchpad);
    auto p=pointerProperties("Device Enabled (1):\t1\nlibinput Tapping Enabled (2):\t1\nlibinput Tapping Drag Enabled (3): 1\nlibinput Tapping Drag Lock Enabled (4): 0\nlibinput Tapping Drag Lock Enabled Default (5): 1\n");check(p.enabled==1&&p.tapping==1&&p.drag==1&&p.dragLock==0&&p.libinput&&!p.synaptics);
    p=pointerProperties("Device Enabled (1): 1\nDevice Enabled (1): 0\nlibinput Tapping Enabled (2): 3\n");check(!p.enabled&&!p.tapping);
    auto l=inputLogSignals("libinput: spurious button release\nMouse disconnect\npsmouse timeout\nlibinput SYN_DROPPED\nApplication error not input\n");check(l.debounce==1&&l.reconnect==1&&l.driver==1&&l.dropped==1);
    auto savedPointer=parsePointerRecovery("SPRP1 2 0 8\n");check(savedPointer&&savedPointer->slot==2&&savedPointer->before==0&&savedPointer->after==8);
    for(const auto* bad:{"", "SPRP1 2 8 0\n", "SPRP1 3 0 8\n", "SPRP1 2 0 9\n", "SPRP1 02 0 8\n", "SPRP1 2 0 8", "SPRP1 2 0 8\nextra", "SPRP2 2 0 8\n"})check(!parsePointerRecovery(bad));
    auto savedTheme=parseThemeRecovery("SPRT1 Custom Adwaita\n");check(savedTheme&&savedTheme->before=="Custom"&&savedTheme->after=="Adwaita");
    for(const auto* bad:{"", "SPRT1 Custom Other\n", "SPRT1 Custom ../Adwaita\n", "SPRT1 Adwaita Adwaita\n", "SPRT1 Custom Adwaita", "SPRT1 Custom Adwaita\nextra"})check(!parseThemeRecovery(bad));
    auto lifecycle=inputLogSignals("(II) event3 - Synaptics Touchpad: device removed\n(II) event3 - mouse: is tagged by udev as mouse\nGtk-WARNING: Theme parsing error: gtk.css:121\nmouse disconnect\n");check(lifecycle.lifecycle==2&&lifecycle.themeErrors==1&&lifecycle.reconnect==1);
    std::set<std::string> cursors;
    auto evidence=inputJournalEvidence(R"({"MESSAGE":"libinput spurious release","__CURSOR":"a"}
{"MESSAGE":"mouse disconnect","__CURSOR":"b"}
{"MESSAGE":"libinput spurious release","__CURSOR":"a"}
{"MESSAGE":"normal","__CURSOR":"c","OTHER":"mouse disconnect"}
{"MESSAGE":[1,2],"__CURSOR":"d"}
{"MESSAGE":"mouse timeout"}
{"MESSAGE":"mouse timeout","__CURSOR":"e"}junk
)",cursors);
    check(evidence.valid==3&&evidence.duplicates==1&&evidence.malformed==3&&evidence.partial);
    check(evidence.signals.debounce==1&&evidence.signals.reconnect==1&&evidence.signals.driver==0);
    evidence=inputJournalEvidence(R"({"MESSAGE":"mouse disconnect","__CURSOR":"b"}
{"MESSAGE":"libinput SYN_DROPPED","__CURSOR":"f"}
)",cursors);check(evidence.valid==1&&evidence.duplicates==1&&evidence.signals.dropped==1&&!evidence.partial);
    evidence=inputJournalEvidence(std::string(262145,'x'),cursors);check(evidence.partial&&evidence.valid==0);
    evidence=inputJournalEvidence(R"({"MESSAGE":"mouse timeout","M\u0045SSAGE":"normal","__CURSOR":"duplicate"}
{"MESSAGE":"normal","__CURSOR":"g","nested":{"a":1,"a":2}}
)",cursors);check(evidence.malformed==2&&evidence.valid==0&&evidence.partial);
    check(!advisoryResponse(R"({"response":"one","respon\u0073e":"two","done":true})"));
    auto issues=parsePublicIssues(0,R"([{"iid":7,"title":"Drag trouble","state":"opened","confidential":false,"web_url":"https://gitlab.xfce.org/xfce/xfce4-settings/-/issues/7"}])");check(issues&&issues->size()==1&&issues->front().iid==7);
    check(!parsePublicIssues(1,R"([{"iid":7,"title":"Drag trouble","state":"opened","confidential":false,"web_url":"https://gitlab.xfce.org/xfce/xfce4-settings/-/issues/7"}])"));
    check(!parsePublicIssues(0,R"([{"iid":7,"title":"Drag trouble","state":"opened","confidential":true,"web_url":"https://gitlab.xfce.org/xfce/xfce4-settings/-/issues/7"}])"));
    check(!parsePublicIssues(0,R"([{"iid":7,"title":"Drag trouble","state":"opened","confidential":false,"web_url":"https://attacker.example/7"}])"));
    check(!parsePublicIssues(2,"[]"));check(parsePublicIssues(0,"[]")->empty());check(!parsePublicIssues(0,"[]junk"));
    auto notes=parsePublicNotes(R"([{"system":false,"internal":false,"body":"review\nthis"},{"system":true,"internal":false,"body":"hidden"},{"system":false,"internal":true,"body":"private"},{"system":false,"body":"unknown visibility"}])");check(notes&&notes->size()==1&&notes->front()=="review this");
    check(!parsePublicNotes(R"([{"body":"x","body":"y"}])"));check(!parsePublicNotes("{}"));
    auto h=inputUpdateHistory("2026-12-01 10:01:00 upgrade xfce4-settings:amd64 4.18.2-1 4.18.2-2\n2026-12-01 10:02:00 upgrade secret-app:amd64 1 2\n2026-12-01 10:03:00 upgrade libinput10:amd64 1.25 1.26\n2026-12-01 10:04:00 upgrade xfwm4:amd64 bad/path 4\n");check(h.size()==2);check(h[0].find("xfce4-settings")!=std::string::npos);check(h[1].find("libinput10")!=std::string::npos);
    check(inputUpdateHistory("2026-12-XX 10:00:00 upgrade xfwm4:amd64 1 2\n").empty());check(pointerDevices(std::string(262145,'a')).empty());
    check(!pointerRepairProposal({400,5,8}));check(!pointerRepairProposal({std::nullopt,std::nullopt,std::nullopt}));
    auto plan=pointerRepairProposal({400,5,0});check(plan&&plan->slot==2&&plan->before==0&&plan->after==8);check(validPointerRepair(*plan));check(validPointerRepair({2,8,0}));check(!validPointerRepair({3,8,0}));check(!validPointerRepair({2,8,9}));check(!validPointerRepair({2,-1,8}));
    check(validAdvisoryModel("qwen2.5:0.5b"));check(!validAdvisoryModel("https://x"));check(!validAdvisoryModel("model:cloud"));check(!validAdvisoryModel("model\n"));
    const auto models=R"({"models":[{"name":"big:latest","size":3000000000},{"name":"small:latest","size":400000000},{"name":"cloud:latest","size":1},{"name":"remote:latest","size":1,"remote_host":"x"}]})";
    check(chooseInstalledAdvisoryModel(models)=="small:latest");check(chooseInstalledAdvisoryModel(models,"big:latest")=="big:latest");check(!chooseInstalledAdvisoryModel(models,"missing"));check(!chooseInstalledAdvisoryModel(models,"cloud:latest"));check(!chooseInstalledAdvisoryModel("{}"));
    auto community=communityResearchLeads(R"({"items":[{"title":"Package question","question_id":42,"accepted_answer_id":43,"score":3}]})");check(community&&community->find("https://askubuntu.com/a/43")!=std::string::npos);
    check(!communityResearchLeads(R"({"items":[],"error_id":502})"));check(!communityResearchLeads(R"({"items":[],"items":[]})"));
    check(communityResearchLeads(R"({"items":[{"title":"bad","question_id":42,"accepted_answer_id":-1,"score":3}]})")->empty());
    const auto answer=R"({"items":[{"answer_id":43,"is_accepted":true,"body":"<p>Check the evidence.</p><pre><code>SECRET COMMAND</code></pre><p>Compare logs.</p>","owner":{"display_name":"Fixture author"},"content_license":"CC BY-SA 4.0"}]})";
    auto excerpt=communityAnswerExcerpt(43,answer);check(excerpt&&excerpt->find("Compare logs")!=std::string::npos&&excerpt->find("SECRET COMMAND")==std::string::npos&&excerpt->find("Fixture author")!=std::string::npos);
    check(!communityAnswerExcerpt(44,answer));check(!communityAnswerExcerpt(43,R"({"items":[{"answer_id":43,"is_accepted":false,"body":"not accepted"}]})"));
    auto bounded=boundedAdvisoryEvidence(std::string(24000,'x'),std::string(5000,'y'));check(bounded.size()<16000&&bounded.find("Evidence excerpt")!=std::string::npos);check(advisoryRequest("fixture",bounded).has_value());
    auto online=hostedAdvisoryRequest("Storage safety: HOLD /home/private-name\nPackages: REVIEW secret-token\nother raw log", "Public answer https://askubuntu.com/a/43");
    check(online&&online->find("storage hold")!=std::string::npos&&online->find("review flagged")!=std::string::npos&&online->find("private-name")==std::string::npos&&online->find("secret-token")==std::string::npos&&online->find("other raw log")==std::string::npos);
    check(!hostedAdvisoryRequest("", ""));
    check(hostedAdvisoryResponse(R"({"choices":[{"finish_reason":"stop","message":{"content":"{\"observations\":[\"Evidence\"],\"hypotheses\":[\"Unknown\"],\"missing_evidence\":[\"More data\"],\"read_only_tests\":[\"Compare device\"]}"}}]})").has_value());
    check(!hostedAdvisoryResponse(R"({"choices":[{"finish_reason":"length","message":{"content":"partial"}}]})"));
    check(!hostedAdvisoryResponse(R"({"choices":[],"error":"rate limit"})"));
    check(anonymousModel(R"({"data":[{"id":"model/llama-3.2-instruct","supported_parameters":["response_format"]},{"id":"bad url"}]})")=="model/llama-3.2-instruct");
    check(!anonymousModel(R"({"data":[{"id":"bad url"}]})"));
    auto ar=anonymousRequest(0,"model/llama-3.2-instruct","Storage safety: HOLD /home/private-name\nPackages: REVIEW secret-token\nother raw log","public source");
    check(ar&&ar->find("storage hold")!=ar->npos&&ar->find("review flagged")!=ar->npos&&ar->find("private-name")==ar->npos&&ar->find("secret-token")==ar->npos);
    check(!anonymousRequest(2,"model","evidence",""));
    for(auto invalid:{"auto/paid","llama-3.2-instruct\n","llama-3.2-instruct url","another-model","llama-3.2"})check(!anonymousRequest(0,invalid,"report",""));
    auto third=anonymousRequest(2,"baidu/ernie-5.5-flash-preview:free","Packages: REVIEW /home/private-name","Public reference");
    check(third&&third->find("Critical evaluation")!=third->npos&&third->find("private-name")==third->npos);
    check(!anonymousRequest(2,"baidu/ernie-5.5-flash-preview","evidence",""));
    check(!anonymousRequest(2,"kilo-auto/free","evidence",""));
    check(!anonymousRequest(3,"baidu/ernie-5.5-flash-preview:free","evidence",""));check(!anonymousRequest(1,"paid-model","evidence",""));
    check(!anonymousModel(R"({"data":[{"id":"model/llama-3.2-instruct"}]})"));
    check(ar&&ar->find("json_object")!=ar->npos&&ar->find("public source")==ar->npos);
    const std::string narrow="Storage safety: HOLD\nRoot capacity: NO FLAG IN SAMPLE\nSystem services: NO FLAG IN SAMPLE\nPackages: REVIEW\nCPU/RAM: NO FLAG IN SAMPLE\nCooling: UNKNOWN\nGraphics: NO FLAG IN SAMPLE\n";
    check(relevantProviderVote(narrow,{0,3}));check(relevantProviderVote(narrow,{0,3,5}));check(!relevantProviderVote(narrow,{0,1,2,3,4,5,6}));check(!relevantProviderVote(narrow,{3}));check(!relevantProviderVote(narrow,{}));check(!relevantProviderVote("Packages: UNKNOWN\n",{0,1,2}));check(!relevantProviderVote(narrow,{0,3,7}));
    auto cv=anonymousProviderVotes(4,"@cf/meta/llama-3.3-70b-instruct-fp8-fast",R"({"model":"@cf/meta/llama-3.3-70b-instruct-fp8-fast","checks":[0,3],"advisoryOnly":true})");check(cv&&*cv==std::set<unsigned>({0,3}));
    check(!anonymousProviderVotes(4,"@cf/meta/llama-3.3-70b-instruct-fp8-fast",R"({"model":"@cf/meta/llama-3.3-70b-instruct-fp8-fast","checks":[0,3,3],"advisoryOnly":true})"));
    check(!anonymousProviderVotes(4,"@cf/meta/llama-3.3-70b-instruct-fp8-fast",R"({"model":"@cf/meta/llama-3.3-70b-instruct-fp8-fast","checks":[0,3],"advisoryOnly":false})"));
    check(!anonymousProviderVotes(4,"@cf/meta/llama-3.3-70b-instruct-fp8-fast",R"({"model":"other","checks":[0,3],"advisoryOnly":true})"));
    auto vote=anonymousVotes(R"({"choices":[{"finish_reason":"stop","message":{"content":"{\"checks\":[0,3]}"}}]})");check(vote&&vote->size()==2);
    check(!anonymousVotes(R"({"choices":[{"finish_reason":"stop","message":{"content":"{\"checks\":[0,0]}"}}]})"));
    check(!anonymousVotes(R"({"choices":[{"finish_reason":"stop","message":{"content":"{\"checks\":[9]}"}}]})"));
    check(!anonymousVotes(R"({"choices":[{"finish_reason":"stop","message":{"content":"{\"checks\":[0],\"command\":\"sudo\"}"}}]})"));
    AnonymousPanel panel{vote,std::set<unsigned>{0,1},std::nullopt};
    auto consensus=anonymousConsensus("Storage safety: HOLD\nPackages: NO FLAG IN SAMPLE\n",panel);
    check(consensus.find("1/5")!=consensus.npos&&consensus.find("Local priority: Review storage")!=consensus.npos&&consensus.find("Unconfirmed suggestion: Inspect package")==consensus.npos);
    check(anonymousConsensus("",{}).find("No online inference completed")!=std::string::npos);
    panel[2]=std::set<unsigned>{3};
    auto combined=anonymousConsensus("Storage safety: HOLD\nPackages: REVIEW\n",panel);
    check(combined.find("1/5")!=combined.npos&&combined.find("1 online votes")!=combined.npos&&combined.find("Native review playbook")!=combined.npos);
    check(combined.find("Preserve data first")!=combined.npos);
    check(anonymousTierEnabled(0)&&anonymousTierEnabled(2)&&anonymousTierEnabled(3)&&anonymousTierEnabled(4)&&!anonymousTierEnabled(5));
    auto fourth=anonymousRequest(3,"auto/free","Packages: REVIEW /home/secret","public");check(fourth&&fourth->find("auto/free")!=fourth->npos&&fourth->find("/home/secret")==fourth->npos);
    check(!anonymousRequest(3,"auto/best","evidence",""));
    auto fifth=anonymousRequest(4,"@cf/meta/llama-3.3-70b-instruct-fp8-fast","Packages: REVIEW private-path","public");check(fifth&&fifth->find("flagged")!=fifth->npos&&fifth->find("private-path")==fifth->npos&&fifth->find("public")==fifth->npos);check(!anonymousRequest(4,"blue/DeepSeek-V4.1-Flash","Packages: REVIEW","public"));check(!anonymousRequest(4,"other/model","evidence",""));check(!anonymousRequest(5,"any","evidence",""));
    check(anonymousProviderVotes(3,"auto/free",R"({"model":"nvidia/nemotron-3.5-bolt","choices":[{"finish_reason":"stop","message":{"content":"{\"checks\":[3]}"}}]})").has_value());
    check(!anonymousProviderVotes(3,"auto/free",R"({"model":"baidu/ernie-5.5-flash-preview:free","choices":[{"finish_reason":"stop","message":{"content":"{\"checks\":[3]}"}}]})"));
    check(!anonymousProviderVotes(2,"baidu/ernie-5.5-flash-preview:free",R"({"model":"paid","choices":[{"finish_reason":"stop","message":{"content":"{\"checks\":[3]}"}}]})"));
    check(!anonymousProviderVotes(3,"auto/free",R"({"choices":[{"finish_reason":"stop","message":{"content":"{\"checks\":[3]}"}}]})"));
    AnonymousPanel five{std::set<unsigned>{0,3},std::set<unsigned>{0,3,4},std::set<unsigned>{0,3,4},std::set<unsigned>{0,3,4},std::nullopt};
    const std::string local="Storage safety: HOLD /private/path\nPackages: REVIEW secret-token\nCPU/RAM: UNKNOWN\n";
    auto typed=buildAdvisoryPlan(local,five);check(typed.accepted==4&&typed.checks.size()==3&&typed.checks[0].localPriority&&typed.checks[1].id==3&&typed.checks[2].id==4&&!typed.checks[2].localPriority);
    auto envelope=synthesisRequest(local,five);check(envelope&&envelope->find("/private/path")==envelope->npos&&envelope->find("secret-token")==envelope->npos&&envelope->find("null")!=envelope->npos);
    check(envelope&&validSynthesisEnvelope(*envelope));
    for(auto invalid:{R"({"consent":false,"states":["hold","unknown","unknown","flagged","unknown","unknown","unknown"],"votes":[[3],[3],null,null,null]})",R"({"consent":true,"states":["hold","unknown","unknown","flagged","unknown","unknown","unknown"],"votes":[[3],null,null,null,null]})",R"({"consent":true,"states":["hold","unknown","unknown","flagged","unknown","unknown","unknown"],"votes":[[3,3],[3],null,null,null]})",R"({"consent":true,"states":["hold","unknown","unknown","flagged","unknown","unknown","unknown"],"votes":[[3],[3],null,null,null],"raw":"secret"})",R"({"consent":true,"states":["hold","unknown","unknown","flagged","unknown","unknown","unknown"],"votes":[[7],[3],null,null,null]})"})check(!validSynthesisEnvelope(invalid));
    check(envelope&&validSynthesisReply(*envelope,R"({"checks":[4],"successfulTiers":4,"advisoryOnly":true})"));
    check(!validSynthesisReply(*envelope,R"({"checks":[5],"successfulTiers":4,"advisoryOnly":true})"));
    check(!validSynthesisReply(*envelope,R"({"checks":[4],"successfulTiers":3,"advisoryOnly":true})"));
    check(!validSynthesisReply(*envelope,R"({"checks":[4],"successfulTiers":4,"advisoryOnly":false})"));
    check(!validSynthesisReply(*envelope,"malformed"));
    auto synthesized=admitSynthesis(local,five,R"({"checks":[4],"successfulTiers":4,"advisoryOnly":true})");check(synthesized&&synthesized->checks.size()==3);
    auto omitted=admitSynthesis(local,five,R"({"checks":[],"successfulTiers":4,"advisoryOnly":true})");check(omitted&&omitted->checks.size()==2);
    for(auto bad:{R"({"checks":[5],"successfulTiers":4,"advisoryOnly":true})",R"({"checks":[3,3],"successfulTiers":4,"advisoryOnly":true})",R"({"checks":[3],"successfulTiers":5,"advisoryOnly":true})",R"({"checks":[3],"successfulTiers":4,"advisoryOnly":false})",R"({"checks":[3],"successfulTiers":4,"advisoryOnly":true,"command":"sudo"})"})check(!admitSynthesis(local,five,bad));
    unsigned sent=0;auto resolved=resolveAdvisoryPlan(local,five,[&](std::string_view body)->std::optional<std::string>{++sent;check(body.find("secret-token")==body.npos);return R"({"checks":[4],"successfulTiers":4,"advisoryOnly":true})";});check(resolved.synthesisAccepted&&sent==1&&resolved.plan.checks.size()==3);
    auto fallback=resolveAdvisoryPlan(local,five,[&](std::string_view)->std::optional<std::string>{++sent;return "malformed";});check(!fallback.synthesisAccepted&&fallback.plan.checks.size()==3&&sent==2);
    auto skipped=resolveAdvisoryPlan(local,{},[&](std::string_view)->std::optional<std::string>{++sent;return "malformed";});check(!skipped.synthesisAccepted&&skipped.plan.checks.size()==2&&sent==3);
    auto finalReport=advisoryResolutionReport(local,five,resolved);check(finalReport.find("Final online synthesis: accepted after native validation")!=finalReport.npos&&finalReport.find("Local priority: Review storage")!=finalReport.npos);
    auto fallbackReport=advisoryResolutionReport(local,five,fallback);check(fallbackReport.find("Final online synthesis: unavailable")!=fallbackReport.npos);
    auto narrowed=resolveAdvisoryPlan(local,five,[](std::string_view)->std::optional<std::string>{return R"({"checks":[],"successfulTiers":4,"advisoryOnly":true})";});
    auto narrowedReport=advisoryResolutionReport(local,five,narrowed);check(narrowed.synthesisAccepted&&narrowedReport.find("Unconfirmed suggestion: Measure memory")!=narrowedReport.npos&&narrowedReport.find("Local priority: Inspect package")!=narrowedReport.npos);
    five[3]=std::set<unsigned>{8};check(!synthesisRequest(local,five));check(buildAdvisoryPlan(local,five).accepted==3);
    AnonymousPanel limited{};limited[4]=std::set<unsigned>{0,3,5};
    auto single=synthesisRequest(narrow,limited);check(single&&validSynthesisEnvelope(*single));
    auto result=resolveAdvisoryPlan(narrow,limited,[](std::string_view)->std::optional<std::string>{return R"({"checks":[0,3],"successfulTiers":1,"advisoryOnly":true})";});
    check(result.synthesisAccepted&&result.plan.accepted==1&&result.plan.checks.size()==2);
    check(advisoryResolutionReport(narrow,limited,result).find("limited corroboration")!=std::string::npos);
    check(!admitSynthesis(narrow,limited,R"({"checks":[0,3,5],"successfulTiers":1,"advisoryOnly":true})"));
    check(!admitSynthesis(narrow,limited,R"({"checks":[3],"successfulTiers":1,"advisoryOnly":true})"));
    for(unsigned tier=0;tier<=AnonymousTierCount;++tier){AnonymousPanel panel{};if(tier<AnonymousTierCount)panel[tier]=std::set<unsigned>{0,3,5};auto req=synthesisRequest(narrow,panel);check(req&&validSynthesisEnvelope(*req));auto count=tier==AnonymousTierCount?0:1;auto reply=std::string(R"({"checks":[0,3],"successfulTiers":)")+std::to_string(count)+R"(,"advisoryOnly":true})";auto r=resolveAdvisoryPlan(narrow,panel,[&](std::string_view){return std::optional<std::string>{reply};});check(r.synthesisAccepted&&r.plan.accepted==static_cast<unsigned>(count)&&r.plan.checks.size()==2);check(!admitSynthesis(narrow,panel,std::string(R"({"checks":[0,3,5],"successfulTiers":)")+std::to_string(count)+R"(,"advisoryOnly":true})"));}
    limited[4]=std::set<unsigned>{3};single=synthesisRequest(narrow,limited);check(single&&!validSynthesisEnvelope(*single));
    limited[4]=std::set<unsigned>{0,1,3};single=synthesisRequest(narrow,limited);check(single&&!validSynthesisEnvelope(*single));
    limited[4]=std::set<unsigned>{};single=synthesisRequest("Cooling: UNKNOWN\n",limited);check(single&&!validSynthesisEnvelope(*single));
    for(const auto& bad: {std::set<unsigned>{3},std::set<unsigned>{0,1,3},std::set<unsigned>{0,2,3,4,5}}){
        AnonymousPanel irrelevant{std::set<unsigned>{0,3,5},bad};auto invalidEnvelope=synthesisRequest(narrow,irrelevant);check(invalidEnvelope&&!validSynthesisEnvelope(*invalidEnvelope));
        check(!admitSynthesis(narrow,irrelevant,R"({"checks":[0,3],"successfulTiers":2,"advisoryOnly":true})"));
        auto native=buildAdvisoryPlan(narrow,irrelevant);check(native.accepted==1&&native.checks.size()==2);
    }
    // Repeated categories, mixed evidence and arbitrary words cannot erase a hold.
    for(const auto& report:{"Storage safety: NO FLAG IN SAMPLE\nStorage safety: HOLD\n","Storage safety: HOLD\nStorage safety: NO FLAG IN SAMPLE\n"}){
        auto p=buildAdvisoryPlan(report,{});check(p.checks.size()==1&&p.checks[0].id==0&&p.checks[0].localPriority);
    }
    check(buildAdvisoryPlan("Packages: not REVIEW; arbitrary log text\n",{}).checks.empty());
    check(buildAdvisoryPlan("Packages: REVIEWED\n",{}).checks.empty());
    check(buildAdvisoryPlan("Graphics: 1 DRM card rows; journal REVIEW. Check driver.\n",{}).checks.size()==1);
    check(buildAdvisoryPlan("Root capacity: NO FLAG IN SAMPLE space; REVIEW inodes; UNKNOWN read-only root.\n",{}).checks.size()==1);
    check(buildAdvisoryPlan("System services: NO FLAG IN SAMPLE; user services: REVIEW.\n",{}).checks.size()==1);
    check(buildAdvisoryPlan("CPU/RAM: NO FLAG IN SAMPLE memory pressure; OOM journal REVIEW; offline RAM.\n",{}).checks.size()==1);
    check(!anonymousProviderVotes(3,"auto/free",R"({"model":"nvidia/unqualified","choices":[{"finish_reason":"stop","message":{"content":"{\"checks\":[3]}"}}]})"));
    check(!anonymousProviderVotes(3,"auto/paid",R"({"model":"nvidia/nemotron-3.5-bolt","choices":[{"finish_reason":"stop","message":{"content":"{\"checks\":[3]}"}}]})"));
    auto fplan=buildAdvisoryPlan(local,AnonymousPanel{std::set<unsigned>{0,3,4},std::set<unsigned>{0,3,4}});
    auto freshReport=advisoryFollowupReport(local,"Storage safety: UNKNOWN\nPackages: NO FLAG IN SAMPLE\nCPU/RAM: NO FLAG IN SAMPLE\nCooling: REVIEW\n",fplan);
    check(freshReport.find("retain original local review")!=freshReport.npos&&freshReport.find("new local review required")!=freshReport.npos&&freshReport.find("discard stale online recommendation")!=freshReport.npos);
    auto req=advisoryRequest("fixture", "report \"quoted\"\n");check(req&&req->find("\\\"quoted\\\"")!=req->npos);check(!advisoryRequest("fixture",std::string(16001,'x')));
    auto reply=advisoryResponse(R"({"response":"{\"observations\":[\"Evidence\"],\"hypotheses\":[\"Unknown\"],\"missing_evidence\":[\"More data\"],\"read_only_tests\":[\"Compare device\"]}","done":true})");check(reply&&reply->find("UNVERIFIED AI ADVICE")!=reply->npos);check(!advisoryResponse(R"({"response":"run","done":false})"));check(!advisoryResponse(R"({"response":"run","done":true,"error":"bad"})"));check(!advisoryResponse(R"({"response":"run","done":true}junk)"));
    // Model output cannot create a new executable route, hide a duplicate key,
    // or impersonate the application-controlled section boundaries.
    auto wrap=[](const std::string& text){std::string escaped;for(char c:text){if(c=='"'||c=='\\')escaped+='\\';escaped+=c;}return "{\"done\":true,\"response\":\""+escaped+"\"}";};
    const std::string good=R"({"observations":["Evidence"],"hypotheses":["Unknown"],"missing_evidence":["More data"],"read_only_tests":["Compare device"]})";
    check(advisoryResponse(wrap(good)).has_value());
    check(!advisoryResponse(wrap("unstructured advice")));
    for(const auto& extra:{std::string(R"(,"command":"sudo rm -rf /"})"),std::string(R"(,"observations":["duplicate"]})"),std::string(R"(,"tool_calls":[]})")})check(!advisoryResponse(wrap(good.substr(0,good.size()-1)+extra)));
    for(const auto& item:{std::string("[]"),std::string("[42]"),std::string(R"([" "])"),std::string(R"(["bad\u0000value"])"),std::string(R"(["bad\nsection"])"),std::string(R"(["bad\u001b[2J"])"),std::string("[\""+std::string(513,'x')+"\"]"),std::string(R"(["1","2","3","4","5","6","7"])" )}){
        auto bad=good;bad.replace(bad.find(R"(["Evidence"])"),12,item);check(!advisoryResponse(wrap(bad)));
    }
    check(!advisoryResponse(wrap(good+" trailing")));
    check(!advisoryResponse(wrap(good.substr(0,good.size()-1))));
    check(advisoryResponse(wrap(good))->find("no AI text is executable")!=std::string::npos);
    unsigned reads=0,writes=0,receipts=0;int value=0;
    auto read=[&]()->std::optional<int>{++reads;return value;};auto receipt=[&]{++receipts;return true;};auto write=[&](int v){++writes;value=v;return true;};
    auto outcome=pointerRepairTransaction({2,0,8},read,receipt,write);check(outcome.state==PointerRepairState::Verified&&outcome.observed==8&&reads==3&&writes==1&&receipts==1);
    outcome=pointerRepairTransaction({2,0,8},read,receipt,write);check(outcome.state==PointerRepairState::Stale&&writes==1&&receipts==1);
    value=0;outcome=pointerRepairTransaction({2,0,8},read,[]{return false;},write);check(outcome.state==PointerRepairState::ReceiptFailed&&writes==1);
    outcome=pointerRepairTransaction({2,0,8},read,[&]{value=1;return true;},write);check(outcome.state==PointerRepairState::Stale&&writes==1);
    value=0;outcome=pointerRepairTransaction({2,0,8},read,receipt,[&](int v){++writes;value=v;return false;});check(outcome.state==PointerRepairState::Uncertain&&outcome.observed==8&&writes==2);
    value=0;outcome=pointerRepairTransaction({2,0,8},read,receipt,[&](int){++writes;return true;});check(outcome.state==PointerRepairState::Uncertain&&outcome.observed==0&&writes==3);
    value=0;auto failedRead=[]()->std::optional<int>{throw 1;};
    outcome=pointerRepairTransaction({2,0,8},failedRead,receipt,write);check(outcome.state==PointerRepairState::Stale&&writes==3);
    outcome=pointerRepairTransaction({2,0,8},read,[]()->bool{throw 1;},write);check(outcome.state==PointerRepairState::ReceiptFailed&&writes==3);
    outcome=pointerRepairTransaction({2,0,8},read,receipt,[&](int v)->bool{value=v;++writes;throw 1;});check(outcome.state==PointerRepairState::Uncertain&&outcome.observed==8&&writes==4);
    value=0;unsigned calls=0;outcome=pointerRepairTransaction({2,0,8},[&]()->std::optional<int>{if(++calls==3)throw 1;return value;},receipt,write);check(outcome.state==PointerRepairState::Uncertain&&!outcome.observed&&writes==5);
    // Whole wizard control-flow fixtures, never invoke the real write route.
    unsigned collects=0,saves=0,executes=0,learned=0;bool lastResolved=false;int current=0;bool allowSave=true,durable=true,throwExecute=false;PointerRepairState state=PointerRepairState::Verified;
    DiagnosisWizardServices services{[&](bool pointer){++collects;return std::string(pointer?"after":"before");},[&]()->std::optional<PointerRepair>{return pointerRepairProposal({400,5,current});},[&](const std::string&){++saves;return allowSave;},[&](PointerRepair q){++executes;if(throwExecute)throw 1;if(state==PointerRepairState::Verified)current=q.after;return PointerRepairExecution{state,"fixture outcome\n",durable};},[&](unsigned slot,bool resolved){check(slot==2);++learned;lastResolved=resolved;return true;}};
    auto wizard=[&](const std::string& input){std::istringstream in(input);std::ostringstream out;int rc=runDiagnosisWizard(in,out,services);return std::make_pair(rc,out.str());};
    auto w=wizard("NO\n");check(w.first!=0&&executes==0&&saves==0&&w.second.find("Cancelled")!=w.second.npos);
    allowSave=false;w=wizard("APPLY\n");check(w.first!=0&&executes==0&&saves==1);allowSave=true;
    state=PointerRepairState::Uncertain;w=wizard("APPLY\nFIXED\n");check(w.first!=0&&executes==1&&current==0&&w.second.find("STEP 4")==w.second.npos);state=PointerRepairState::Verified;
    w=wizard("APPLY\nFIXED\n");check(w.first==0&&executes==2&&current==8&&w.second.find("STEP 4")!=w.second.npos&&learned==1&&lastResolved);
    w=wizard("APPLY\nFIXED\n");check(w.first!=0&&executes==2&&w.second.find("No supported")!=w.second.npos);
    current=0;w=wizard("APPLY\nRESTORE\nNO\n");check(w.first!=0&&executes==3&&current==8&&w.second.find("Reversal cancelled")!=w.second.npos);
    current=0;w=wizard("APPLY\nRESTORE\nAPPLY\n");check(w.first!=0&&executes==5&&current==0&&w.second.find("Post-reversal evidence")!=w.second.npos);
    durable=false;w=wizard("APPLY\nFIXED\n");check(w.first!=0&&executes==6&&current==8&&w.second.find("acceptance cannot pass")!=w.second.npos);durable=true;
    check(learned==1);current=0;throwExecute=true;w=wizard("APPLY\n");check(w.first!=0&&executes==7&&w.second.find("inspect current state")!=w.second.npos);
    throwExecute=false;current=0;w=wizard("APPLY\nNOT FIXED\nRESTORE\nAPPLY\n");check(w.first!=0&&learned==2&&!lastResolved&&current==0);
    current=0;allowSave=true;durable=true;state=PointerRepairState::Verified;
    auto guided=prepareGuidedPointerTrial({2,0,8},services);check(guided.eligible&&current==8);auto reverse=reviewedPointerReversal(guided);check(reverse&&reverse->slot==2&&reverse->before==8&&reverse->after==0);
    auto fresh=[&]()->std::optional<int>{return current;};auto saveResult=[](const std::string& text){return text.find("Not causal proof")!=text.npos;};auto learnResult=[&](unsigned slot,bool resolved){check(slot==2&&!resolved);++learned;return true;};
    auto priorLearn=learned;check(acceptGuidedPointerTrial(guided,false,fresh,saveResult,learnResult)==SymptomAcceptance::Recorded&&learned==priorLearn+1);
    check(acceptGuidedPointerTrial(guided,false,fresh,saveResult,learnResult)==SymptomAcceptance::Ineligible&&learned==priorLearn+1);check(reviewedPointerReversal(guided).has_value());
    current=0;guided=prepareGuidedPointerTrial({2,0,8},services);current=7;check(acceptGuidedPointerTrial(guided,false,fresh,saveResult,learnResult)==SymptomAcceptance::Stale);
    current=0;guided=prepareGuidedPointerTrial({2,0,8},services);check(acceptGuidedPointerTrial(guided,false,fresh,[](const std::string&){return false;},learnResult)==SymptomAcceptance::ReceiptFailed);
    current=0;guided=prepareGuidedPointerTrial({2,0,8},services);check(acceptGuidedPointerTrial(guided,false,fresh,saveResult,[](unsigned,bool){return false;})==SymptomAcceptance::LearningFailed);
    current=0;durable=false;guided=prepareGuidedPointerTrial({2,0,8},services);check(!guided.eligible&&!reviewedPointerReversal(guided));durable=true;
    current=0;allowSave=false;auto priorExec=executes;guided=prepareGuidedPointerTrial({2,0,8},services);check(!guided.eligible&&executes==priorExec);allowSave=true;
    current=0;state=PointerRepairState::Uncertain;guided=prepareGuidedPointerTrial({2,0,8},services);check(!guided.eligible&&!reviewedPointerReversal(guided));state=PointerRepairState::Verified;
    check(!prepareGuidedPointerTrial({2,8,0},services).eligible);
    for(auto bad:{"", "--help", "../Mint-Y", "a/b", "a b", "a;id", "a\nb"})check(!validThemeName(bad));
    check(!validThemeName(std::string(65,'a')));check(validThemeName("Windows-10"));check(validThemeRepair({"Windows-10","Mint-Y"}));check(validThemeRepair({"Mint-Y","Windows-10"}));check(!validThemeRepair({"A","B"}));check(!validThemeRepair({"Mint-Y","Mint-Y"}));
    std::string theme="Windows-10";unsigned themeWrites=0,themeReceipts=0;
    ThemeRepair themePlan{"Windows-10","Mint-Y"};ThemeRepairServices ts{[&]()->std::optional<std::string>{return theme;},[&]{++themeReceipts;return true;},[&](const std::string& target){++themeWrites;theme=target;return true;}};
    check(themeRepairTransaction(themePlan,ts)==PointerRepairState::Verified&&theme=="Mint-Y"&&themeWrites==1&&themeReceipts==1);
    check(themeRepairTransaction(themePlan,ts)==PointerRepairState::Stale&&themeWrites==1);
    check(themeRepairTransaction({"Mint-Y","Windows-10"},ts)==PointerRepairState::Verified&&theme=="Windows-10"&&themeWrites==2);
    auto testTheme=ts;testTheme.receipt=[]{return false;};check(themeRepairTransaction(themePlan,testTheme)==PointerRepairState::ReceiptFailed&&themeWrites==2);
    testTheme=ts;testTheme.receipt=[&]{theme="Other";return true;};check(themeRepairTransaction(themePlan,testTheme)==PointerRepairState::Stale&&themeWrites==2);
    theme="Windows-10";testTheme=ts;testTheme.write=[&](const std::string& target){theme=target;++themeWrites;return false;};check(themeRepairTransaction(themePlan,testTheme)==PointerRepairState::Uncertain&&themeWrites==3);
    theme="Windows-10";testTheme=ts;testTheme.write=[](const std::string&)->bool{throw 1;};check(themeRepairTransaction(themePlan,testTheme)==PointerRepairState::Uncertain);
    testTheme=ts;testTheme.read=[]()->std::optional<std::string>{return {};};check(themeRepairTransaction(themePlan,testTheme)==PointerRepairState::Stale);
    PointerTrial trial;trial.press(100);trial.motion(true);trial.release(3100);trial.press(3150);trial.press(3151);trial.release(3200);trial.release(3300);check(trial.presses==3&&trial.releases==3&&trial.longestHoldMs==3000&&trial.rapidRepeats==1&&trial.duplicatePresses==1&&trial.unpairedReleases==1&&trial.dragMotions==1);
    trial={};trial.press(0xfffffff0u);trial.release(0x10u);check(trial.longestHoldMs==32);
    std::mt19937 rng(41);for(unsigned i=0;i<10000;++i){std::string s;for(unsigned j=0,len=rng()%100;j<len;++j)s+=char(rng()%256);auto z=pointerInteger(s);check(!z||*z>=0);check(pointerDevices(s).size()<=16);check(inputUpdateHistory(s).size()<=16);(void)pointerProperties(s);(void)inputLogSignals(s);}
    check(std::string(diagnosticResearchUrl()).find("https://www.google.com/search?q=")==0);
    // Production orchestration with all five provider-availability combinations.
    // No network calls, privileged mutations or hidden retries in these fixtures.
    const std::string pipelineLocal="Storage safety: HOLD\nPackages: REVIEW\nCPU/RAM: UNKNOWN\nRoot capacity: OK\n";
    for(unsigned mask=0;mask<32;++mask)for(unsigned failure=0;failure<3;++failure){
        AdvisoryPipelineServices svc;svc.enabled.fill(true);
        std::array<unsigned,5> calls{};unsigned researchCalls=0,synthCalls=0,followCalls=0,accepted=0;
        for(unsigned i=0;i<5;++i)if(mask&(1u<<i))++accepted;
        svc.research=[&]()->std::string{++researchCalls;if(failure==1)throw std::runtime_error("fixture research");return "PUBLIC FIXTURE\n";};
        svc.provider=[&](unsigned i)->std::optional<std::set<unsigned>>{++calls[i];if(mask&(1u<<i))return std::set<unsigned>{0,3,4};if(failure==0)return {};if(failure==1)throw std::runtime_error("fixture provider");return std::set<unsigned>{3,8};};
        svc.synthesis=[&](std::string_view body)->std::optional<std::string>{++synthCalls;check(validSynthesisEnvelope(body));if(failure==1)throw std::runtime_error("fixture synth");if(failure==2)return "{malformed";return {};};
        svc.followup=[&]()->std::string{++followCalls;if(failure==2)throw std::runtime_error("fixture followup");return "Storage safety: OK\nPackages: OK\n";};
        const auto output=runAdvisoryPipeline(pipelineLocal,true,svc);
        check(output.find(std::to_string(accepted)+"/5 online advisory responses accepted")!=output.npos);
        check(output.find("Local priority: Review storage")!=output.npos&&output.find("Local priority: Inspect package")!=output.npos);
        check(output.find("FULL LOCAL REPORT\n"+pipelineLocal)!=output.npos);
        check((output.find("Corroborated read-only suggestion: Measure memory")!=output.npos)==(accepted>=2));
        check(researchCalls==1&&synthCalls==1&&followCalls==1);
        for(auto c:calls)check(c==1);
        if(failure==2)check(output.find("Original local priorities retained")!=output.npos);
        if(failure==1)check(output.find("Public research failed")!=output.npos);
        if(mask==0)check(output.find("Local evidence only")!=output.npos);
    }
    {
        AdvisoryPipelineServices svc;svc.enabled.fill(true);unsigned calls=0;
        svc.research=[&]()->std::string{++calls;throw std::runtime_error("unexpected");};
        svc.provider=[&](unsigned)->std::optional<std::set<unsigned>>{++calls;return {};};
        svc.synthesis=[&](std::string_view)->std::optional<std::string>{++calls;return {};};
        auto localOnly=runAdvisoryPipeline(pipelineLocal,false,svc);check(calls==0&&localOnly.find(pipelineLocal)!=localOnly.npos);
        auto missing=runAdvisoryPipeline("",true,svc);check(calls==0&&missing.find("UNAVAILABLE")!=missing.npos);
        svc.enabled.fill(false);svc.research={};svc.synthesis={};svc.followup=[] {return std::string{};};
        auto disabled=runAdvisoryPipeline(pipelineLocal,true,svc);check(calls==0&&disabled.find("Original local priorities retained")!=disabled.npos);
    }
    std::cout<<n<<" assertions passed\n";
}
