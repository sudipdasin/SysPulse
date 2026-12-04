// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/admin_request.hpp"
#include "syspulse/native/admin_session.hpp"
#include <iostream>
#include <unistd.h>
using namespace syspulse::native;
int main(){
    const std::pair<Operation,Operation> pairs[]={{Operation::Clean,Operation::PreviewClean},{Operation::ApplyUpgrade,Operation::PreviewUpgrade},{Operation::ApplyRepair,Operation::PreviewRepair},{Operation::TrimRoot,Operation::PreviewTrim}};
    for(auto p:pairs)if(routineAction(p.first,false)!=p.second||routineAction(p.first,true)!=p.first)return 1;
    for(auto op:{Operation::CompositorStatus,Operation::CompositorEnable,Operation::CompositorDisable,Operation::TrimTimerStatus,Operation::TrimTimerEnable,Operation::TrimTimerDisable}){
        auto c=commandFor(op);if(!c||commandFor(op,"arbitrary")||routineAction(op,false)!=op)return 2;
        bool timerChange=op==Operation::TrimTimerEnable||op==Operation::TrimTimerDisable;
        if(c->admin!=timerChange||bool(adminRequestFor(*c))!=timerChange)return 3;
        if(timerChange){auto r=adminRequestFor(*c);auto f=encodeAdminRequest(*r);if(!f||parseAdminRequest(*f+" arbitrary.timer")||c->args.back()!="fstrim.timer")return 4;}
    }
    auto enable=commandFor(Operation::CompositorEnable),disable=commandFor(Operation::CompositorDisable);
    if(enable->args!=std::vector<std::string>{"-c","xfwm4","-p","/general/use_compositing","-s","true"}||disable->args.back()!="false")return 5;
    Job j;auto changed=*enable;changed.args[3]="/general/other";if(j.start(changed))return 6;
    changed=*enable;changed.args.push_back("--create");if(j.start(changed))return 7;
    auto timer=commandFor(Operation::TrimTimerEnable);timer->args.back()="arbitrary.timer";if(adminRequestFor(*timer)||j.start(*timer))return 8;
    if(getuid()==0&&(j.start(*enable)||j.start(*disable)))return 9;
    if(!routineStateMatches(Operation::CompositorEnable,{0,false,"true\n"})||routineStateMatches(Operation::CompositorEnable,{0,false,"false\n"})||routineStateMatches(Operation::CompositorEnable,{0,true,"true\n"})||!routineStateMatches(Operation::CompositorDisable,{0,false,"false\n"}))return 10;
    Result timerEnabled{0,false,"LoadState=loaded\nActiveState=active\nUnitFileState=enabled\nNextElapseUSecRealtime=tomorrow\n"};
    if(!routineStateMatches(Operation::TrimTimerEnable,timerEnabled)||routineStateMatches(Operation::TrimTimerDisable,timerEnabled))return 11;
    timerEnabled.output+="UnitFileState=enabled\n";if(routineStateMatches(Operation::TrimTimerEnable,timerEnabled))return 12;
    if(!routineStateMatches(Operation::TrimTimerDisable,{0,false,"LoadState=loaded\nActiveState=inactive\nUnitFileState=disabled\n"}))return 13;
    const std::string active="Id=example.service\nLoadState=loaded\nActiveState=active\nResult=success\n";
    const std::string inactive="Id=example.service\nLoadState=loaded\nActiveState=inactive\nResult=success\n";
    for(auto op:{Operation::StartService,Operation::StartSystemService,Operation::RestartUserService,Operation::RestartSystemService}){
        if(!serviceMutation(op)||!needsPostCheck(op)||!storageSensitive(op)||!serviceStateMatches(op,"example.service",active)||serviceStateMatches(op,"example.service",inactive))return 14;
        for(const auto& bad:{active+"Id=example.service\n",active+"Unexpected=yes\n",std::string("Id=other.service\nLoadState=loaded\nActiveState=active\nResult=success\n"),std::string("Id=example.service\nLoadState=loaded\nActiveState=active\nResult=exit-code\n"),std::string("Id=example.service\nActiveState=active\nResult=success\n")})if(serviceStateMatches(op,"example.service",bad))return 15;
    }
    for(auto op:{Operation::StopService,Operation::StopSystemService})if(!serviceStateMatches(op,"example.service",inactive)||serviceStateMatches(op,"example.service",active)||!storageSensitive(op))return 16;
    for(auto op:{Operation::ListFailedUserServices,Operation::ListFailedSystemServices}){auto cmd=commandFor(op);if(!cmd||cmd->admin||cmd->args.back()!="--state=failed"||commandFor(op,"other.service")||adminRequestFor(*cmd))return 17;}
    if(needsPostCheck(Operation::Audit)||serviceStateMatches(Operation::Audit,"example.service",active)||serviceStateMatches(Operation::StartService,"--bad.service",active)||verifyMaintenanceOutcome(Operation::StartService,"bad;service").find("refused")==std::string::npos)return 18;
    for(auto op:{Operation::ApplyRepair,Operation::ApplyUpgrade,Operation::ConfigurePackages,Operation::WifiEnable,Operation::WifiDisable,Operation::PowerBalanced,Operation::PowerSaver,Operation::PowerPerformance,Operation::EnableCompression,Operation::DisableCompression})if(!needsPostCheck(op))return 19;
    for(const auto* unit:{"--help.service","../a.service","x;id.service","x*.service","a b.service"})if(serviceEvidenceArguments(true,unit,true)||serviceEvidenceArguments(false,unit,false))return 20;
    for(bool system:{false,true}){auto state=serviceEvidenceArguments(system,"fluidsynth.service",false),logs=serviceEvidenceArguments(system,"fluidsynth.service",true);if(!state||!logs||state->back()!="fluidsynth.service"||logs->back()!=(system?"--unit=fluidsynth.service":"--user-unit=fluidsynth.service")||(*logs)[1]!=(system?"--system":"--user"))return 21;}
    for(auto op:{Operation::StopSystemService,Operation::RestartSystemService})if(commandFor(op,"mount-linux-drive.service"))return 22;
    if(selectedServiceEvidence(false,"bad;service").find("refused")==std::string::npos)return 23;
    std::cout<<"Selected service evidence scope, invalid unit refusal and mount service protection passed\n";
    std::cout<<"Service exact-state readback, storage hold, failed-only scope and postcheck routing passed\n";
    std::cout<<"Routine preview routing, reversible fixed XFCE and timer actions, arbitrary target rejection passed\n";
}
