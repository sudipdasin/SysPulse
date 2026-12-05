// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/maintenance_cycle.hpp"
#include "syspulse/native/whole_system.hpp"
#include "syspulse/native/intelligent_diagnosis.hpp"
#include "syspulse/native/autonomous_repair.hpp"
#include "syspulse/native/backup_policy.hpp"
#include "syspulse/native/desktop.hpp"
#include <istream>
#include <ostream>
#include <memory>
#include <unistd.h>
namespace syspulse::native {
namespace {
std::optional<std::string> answer(std::istream& in){std::string s;for(unsigned i=0;i<32;++i){const int c=in.get();if(c==EOF||c==0)return {};if(c=='\n')return s;s+=static_cast<char>(c);}return {};}
std::string bounded(std::string v){if(v.size()>3500){v.resize(3500);v+="\n[Evidence excerpt; full report available separately.]\n";}return v;}
}
MaintenanceCycleState executeMaintenanceCycle(std::istream& in,std::ostream& out,const MaintenanceCycleServices& s){
 using S=MaintenanceCycleState;std::string report="SysPulse coordinated reversible maintenance cycle\n";bool intent=false,verifiedWrite=false;
 auto log=[&](const std::string& v){report+=v+'\n';out<<v<<'\n'<<std::flush;};
 auto finish=[&](S status,const std::string& message){log(message);if(intent){bool durable=false;try{durable=s.receipt(report);}catch(...){}if(!durable){out<<"Final receipt unavailable; inspect private repair journal.\n";return S::Pending;}}return status;};
 auto recovery=[&](){try{if(!verifiedWrite||!s.safe()||!s.exactRecovery())return finish(S::Pending,"Recovery blocked: storage unsafe or exact preimage/current value not established. No retry.");verifiedWrite=false; // at most one rollback attempt, even if later inspection throws
 if(!s.restore())return finish(S::Pending,"Exact rollback not verified; retain recovery records. No retry.");
 log("Rollback verified against original setting.");log("Fresh local evidence after restoration:\n"+bounded(s.diagnose(false)));return finish(S::Restored,"Original setting restored; symptom unresolved.");}catch(...){return finish(S::Pending,"Rollback or final inspection uncertain; review recovery records. No retry.");}};
 try{
  log("Collecting baseline local evidence (no changes).");log(bounded(s.diagnose(false)));
  if(!s.safe())return finish(S::Refused,"Storage unsafe or unknown; repair refused. Protect data first.");
  out<<"Type ONLINE for public research and sanitized evidence to AI services (IP/requests may be retained or used for training), LOCAL for local-only diagnosis, or cancel: "<<std::flush;
  auto consent=answer(in);if(!consent||(*consent!="ONLINE"&&*consent!="LOCAL"))return finish(S::Refused,"Cancelled before backup or mutation.");
  if(*consent=="ONLINE"){log("Online advisory evidence only; no model can authorize a write.");try{log(bounded(s.diagnose(true)));}catch(...){log("Optional online diagnosis unavailable; collecting fresh local evidence.");log(bounded(s.diagnose(false)));}}
  if(!s.safe())return finish(S::Refused,"Storage evidence changed; no repair.");
  auto plan=s.review();if(!plan||plan->empty())return finish(S::Refused,"No exact eligible new reversible setting plan. Review recovery/catalog separately.");
  log("Reviewed native plan:\n"+*plan);
  out<<"Type APPLY to authorize private app-state backup, this exact setting trial and exact rollback if verification or symptom test fails: "<<std::flush;
  if(answer(in)!=std::optional<std::string>("APPLY"))return finish(S::Refused,"Cancelled before backup or mutation.");
  if(!s.safe()||s.review()!=plan)return finish(S::Refused,"Plan or storage evidence changed; no backup or mutation.");
  auto b=s.backup();if(!b||b->empty())return finish(S::Refused,"Verified private app-state backup failed; no setting write.");
  log("Verified app-state backup: "+*b+" (not an OS image). Exact original setting is recorded by the native transaction before writing.");
  if(!s.safe()||s.review()!=plan)return finish(S::Refused,"Plan or storage evidence changed after backup; no mutation.");
  if(!s.receipt(report+"\nIntent only; not proof of mutation or success.\n"))return finish(S::Refused,"Durable cycle intent unavailable; no mutation.");
  intent=true;
  bool applied=false;try{applied=s.apply();}catch(...){}
  verifiedWrite=applied;
  if(!applied)return finish(S::Pending,"Trial did not return a durably verified write. Inspect exact recovery record; no automatic replay or rollback of an uncertain operation.");
  if(!s.safe()||!s.verify())return recovery();
  try{log("Fresh independent local evidence after trial:\n"+bounded(s.diagnose(false)));}catch(...){return recovery();}
  if(!s.safe()||!s.verify())return recovery();
  out<<"Setting read-back verified; retest the original symptom. Type KEEP if improved, FAILED to restore, or cancel to leave recovery pending: "<<std::flush;
  auto result=answer(in);if(result==std::optional<std::string>("FAILED"))return recovery();
  if(result!=std::optional<std::string>("KEEP"))return finish(S::Pending,"Trial left pending; no automatic retries or acceptance.");
  if(!s.safe()||!s.verify())return recovery();
  verifiedWrite=false; // retention may have retired the preimage; never undo an uncertain close
  if(!s.retain())return finish(S::Pending,"Retention not verified; inspect recovery record.");
  return finish(S::Retained,"Exact setting retained; symptom improvement is user-reported, not whole-system health proof.");
 }catch(...){if(intent)return recovery();return finish(S::Refused,"Diagnostic/backup/review unavailable; no mutation authorized.");}
}
int executeSystemMaintenanceCycle(std::istream& in,std::ostream& out,const SystemMaintenanceServices& s){
 std::string report="SysPulse coordinated package and service maintenance\n";
 auto log=[&](std::string v){report+=v+'\n';out<<v<<'\n'<<std::flush;};
 try{
  log(bounded(s.diagnose(false)));
  if(!s.safe()){log("Storage unsafe or unknown. No repair; protect data first.");return 1;}
  out<<"Type ONLINE to send sanitized indicators for AI advisory analysis (services may see IP, retain requests or train on them), LOCAL for local-only, or cancel: "<<std::flush;
  auto a=answer(in);if(!a||(*a!="ONLINE"&&*a!="LOCAL"))return 2;
  if(*a=="ONLINE"){try{log(bounded(s.diagnose(true)));}catch(...){log("Optional online diagnosis unavailable; collecting fresh local evidence.");log(bounded(s.diagnose(false)));}}
  out<<"This pass reviews packages and supported failed services separately. Package writes require a fresh verified OS restore point; failure stops and preserves recovery records. No blind live OS rollback. Type BACKUP to create the private app-state backup and proceed to individual reviews: "<<std::flush;
  if(answer(in)!=std::optional<std::string>("BACKUP")||!s.safe())return 2;
  auto backup=s.backup();if(!backup||backup->empty()||!s.safe()){log("Backup or storage verification failed; no mutation.");return 1;}
  log("Verified app-state backup: "+*backup+" (not an OS restore point).");
  if(!s.receipt(report+"Intent: pending native package/service review.\n")){log("Durable intent unavailable; no mutation.");return 1;}
  int rc=1;try{rc=s.repair();}catch(...){log("Interrupted; inspect recovery record.");}
  log(rc==0?"Native pass and independent package/service checks passed; not proof of functional symptom resolution.":"Native pass unresolved; no subsequent repair or automatic replay. Inspect exact pending recovery and OS snapshot receipt.");
  try{log(bounded(s.diagnose(false)));}catch(...){rc=1;log("Fresh final evidence unavailable.");}
  return s.receipt(report)?rc:1;
 }catch(...){out<<"Cycle interrupted. Inspect pending recovery before retry.\n";return 1;}
}
int runSystemMaintenanceCycle(std::istream& in,std::ostream& out){
 if(!getuid()||getuid()!=geteuid()||getgid()!=getegid()){out<<"Ordinary desktop account required.\n";return 2;}
 return executeSystemMaintenanceCycle(in,out,{autonomousStorageSafe,[](bool online){auto local=wholeSystemCoverage();return online?assistedDiagnosis(local):local;},[]()->std::optional<std::string>{std::string receipt;return backupApplicationState(receipt)?std::optional<std::string>(receipt):std::nullopt;},[](const std::string& text){auto r=savePrivateRepairReceipt(text);return r.published&&r.durable;},[&]{return runAutonomousRepairSequence(in,out);}});
}
int runMaintenanceCycle(std::string_view symptom,std::istream& in,std::ostream& out){
 if(!getuid()||getuid()!=geteuid()||getgid()!=getegid()){out<<"Ordinary desktop account required.\n";return 2;}
 if(symptom=="system")return runSystemMaintenanceCycle(in,out);
 MaintenanceCycleServices s;
 s.safe=autonomousStorageSafe;
 s.diagnose=[](bool online){auto local=wholeSystemCoverage();return online?assistedDiagnosis(local):local;};
 s.backup=[]()->std::optional<std::string>{std::string receipt;return backupApplicationState(receipt)?std::optional<std::string>(receipt):std::nullopt;};
 s.receipt=[](const std::string& text){auto r=savePrivateRepairReceipt(text);return r.published&&r.durable;};
 std::function<int()> priorRecovery;
 auto setup=[&](auto review,auto describe,auto reverse,auto execute,auto keep){
  using Plan=typename decltype(review().plan)::value_type;
  auto chosen=std::make_shared<std::optional<Plan>>();
  auto old=s.safe()?review():decltype(review()){};if(old.reversal&&old.plan){const auto p=*old.plan;priorRecovery=[&,p,review,describe,execute,keep]{
      out<<"Existing exact recovery record (not a new repair): "<<describe(p)<<"\nType RESTORE or KEEP to resolve the previous trial, or cancel: "<<std::flush;
      const auto a=answer(in);if(!a||(*a!="RESTORE"&&*a!="KEEP")||!s.safe())return 1;
      const auto current=review();if(!current.reversal||!current.plan||describe(*current.plan)!=describe(p))return 1;
      if(*a=="KEEP")return keep(p)?0:1;
      auto r=execute(p);out<<r.report;return r.state==PointerRepairState::Verified&&r.durableOutcome?3:1;
  };}
  s.review=[review,describe,chosen]()->std::optional<std::string>{if(!desktopBooleanRecoveryClear())return {};auto r=review();if(!r.plan||r.reversal)return {};auto d=describe(*r.plan);if(*chosen&&describe(**chosen)!=d)return {};*chosen=*r.plan;return d;};
  s.apply=[chosen,execute,&out]{if(!*chosen)return false;auto r=execute(**chosen);out<<r.report;return r.state==PointerRepairState::Verified&&r.durableOutcome;};
  s.exactRecovery=[chosen,review,describe,reverse]{if(!*chosen)return false;auto r=review();return r.plan&&r.reversal&&describe(*r.plan)==describe(reverse(**chosen));};
  s.verify=[chosen,review,describe,reverse]{if(!*chosen)return false;auto r=review();return r.plan&&r.reversal&&!r.originalPresent&&describe(*r.plan)==describe(reverse(**chosen));};
  s.restore=[chosen,reverse,execute,&out]{if(!*chosen)return false;auto r=execute(reverse(**chosen));out<<r.report;return r.state==PointerRepairState::Verified&&r.durableOutcome;};
  s.retain=[chosen,reverse,keep]{return *chosen&&keep(reverse(**chosen));};
 };
 if(symptom=="pointer")setup(reviewPointerRepair,pointerRepairReview,[](PointerRepair p){return PointerRepair{p.slot,p.after,p.before};},executePointerRepair,keepPointerRepair);
 else if(symptom=="theme")setup(reviewThemeRepair,[](const ThemeRepair& p){return "GTK theme "+p.before+" -> "+p.after;},[](const ThemeRepair& p){return ThemeRepair{p.after,p.before};},executeThemeRepair,keepThemeRepair);
 else {const unsigned slot=symptom=="keyboard-slow"?0:symptom=="keyboard-bounce"?1:symptom=="keyboard-sticky"?2:symptom=="graphics-compositor"?3:4;if(slot>=4){out<<"Unsupported reversible route. Use recovery catalog; no changes.\n";return 2;}setup([slot]{return reviewKeyboardRepair(slot);},keyboardRepairReview,[](KeyboardRepair p){return KeyboardRepair{p.slot,p.after,p.before};},executeKeyboardRepair,keepKeyboardRepair);auto verify=s.verify;s.verify=[slot,verify]{return verify()&&readKeyboardSetting(slot)==std::optional<bool>(false);};}
 if(priorRecovery)return priorRecovery();
 return static_cast<int>(executeMaintenanceCycle(in,out,s));
}
}
