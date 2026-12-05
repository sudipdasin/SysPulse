// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/maintenance_cycle.hpp"
#include "syspulse/native/backup.hpp"
#include "syspulse/native/autonomous_repair.hpp"
#include "syspulse/native/intelligent_diagnosis.hpp"
#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <unistd.h>
namespace fs=std::filesystem;
using namespace syspulse::native;
using S=MaintenanceCycleState;
unsigned checks=0;
void check(bool b){++checks;if(!b)throw std::runtime_error("cycle assertion "+std::to_string(checks));}
std::string read(const fs::path& p){std::ifstream in(p,std::ios::binary);return {std::istreambuf_iterator<char>(in),std::istreambuf_iterator<char>()};}
void write(const fs::path& p,const std::string& text){std::ofstream out(p,std::ios::binary|std::ios::trunc);out<<text;out.close();check(static_cast<bool>(out));}
int main(){
 if(!getuid()){std::cout<<"Requires ordinary account for actual native backup fixture.\n";return 77;}
 // Every case uses actual private files and the production BackupReview copy,
 // hash verification and no-overwrite admission. Only the setting adapter is
 // simulated: no live XFCE, packages, hardware or privileged writes.
 for(int mode=0;mode<22;++mode){
  char tmp[]="/tmp/syspulse-cycle-XXXXXX";check(mkdtemp(tmp)!=nullptr);
  struct Cleanup{fs::path p;~Cleanup(){std::error_code e;fs::remove_all(p,e);}} cleanup{tmp};
  auto target=cleanup.p/"setting",backup=cleanup.p/"preimage",restore=cleanup.p/"restored";write(target,"fault\n");
  int safe=0,diagnose=0,online=0,reviews=0,backups=0,writes=0,verify=0,rollback=0,retained=0,receipts=0;
  bool pending=false;std::string digest;
  MaintenanceCycleServices s;
  s.safe=[&]{++safe;return mode!=6&&!(mode==10&&writes>0);};
  s.diagnose=[&](bool net){++diagnose;online+=net;if(net&&(mode==20||mode==21))throw std::runtime_error("online fixture failed");if(mode==21&&!net&&online)throw std::runtime_error("fresh local evidence failed");if(mode==9&&writes==1&&!rollback)throw std::runtime_error("fresh inspection failed");return std::string(net?"Synthetic remote recommendation: never a command":"Fresh native evidence: ")+read(target);};
  s.review=[&]()->std::optional<std::string>{++reviews;if(mode==7&&reviews==2)return "changed plan";if(mode==15&&reviews==3)return "changed after backup";return read(target)=="fault\n"?std::optional<std::string>("fixture setting: fault -> repaired"):std::nullopt;};
  s.backup=[&]()->std::optional<std::string>{++backups;if(mode==3)return {};BackupReview r;if(!r.prepare(target,backup))return {};auto b=r.apply();if(!b.published||!b.durable||read(backup)!="fault\n")return {};digest=b.sha256;return digest;};
  s.receipt=[&](const std::string& text){++receipts;check(text.size()<=16384);if((mode==4&&receipts==1)||(mode==14&&receipts==2))return false;write(cleanup.p/("receipt-"+std::to_string(receipts)),text);return true;};
  s.apply=[&]{++writes;check(backups==1&&receipts==1&&read(backup)=="fault\n");if(mode==5)return false;pending=true;write(target,"repaired\n");return mode!=16;};
  s.verify=[&]{++verify;if(mode==8&&verify==2)return false;return pending&&read(target)=="repaired\n";};
  s.exactRecovery=[&]{return pending&&read(target)=="repaired\n"&&mode!=11;};
  s.restore=[&]{++rollback;if(mode==12)return false;BackupReview r;if(mode==17)write(backup,"tampered\n");if(!r.prepareVerified(backup,restore,digest))return false;auto b=r.apply();if(!b.published||!b.durable||read(target)!="repaired\n")return false;fs::rename(restore,target);pending=false;return read(target)=="fault\n";};
  s.retain=[&]{++retained;if(mode==13)return false;pending=false;return read(target)=="repaired\n";};
  std::string input="LOCAL\nAPPLY\nKEEP\n";
  if(mode==1||mode==12||mode==17)input="LOCAL\nAPPLY\nFAILED\n";
  if(mode==2)input="LOCAL\nNO\n";
  if(mode==11)input="LOCAL\nAPPLY\nFAILED\n";
  if(mode==18||mode==20||mode==21)input="ONLINE\nAPPLY\nKEEP\n";
  if(mode==19)input="LOCAL\nAPPLY\n";
  std::istringstream in(input);std::ostringstream out;auto rc=executeMaintenanceCycle(in,out,s);
  const bool refused=mode==2||mode==3||mode==4||mode==6||mode==7||mode==15||mode==21;
  const bool restored=mode==1||mode==8||mode==9;
  const bool kept=mode==0||mode==18||mode==20;
  check(rc==(refused?S::Refused:restored?S::Restored:kept?S::Retained:S::Pending));
  check(writes==(refused?0:1));
  check(rollback==(restored||mode==12||mode==17?1:0));
  check(online==((mode==18||mode==20||mode==21)?1:0));
  check(read(target)==((refused||mode==5||restored)?"fault\n":"repaired\n"));
  if(kept||restored)check(!pending&&receipts==2&&diagnose>=2);
  if(writes)check(backups==1&&fs::exists(backup));
  if(mode==19||mode==16||mode==11||mode==10||mode==12||mode==17||mode==13)check(pending);
  std::cout<<"Fixture "<<mode<<" outcome "<<static_cast<int>(rc)<<", apply="<<writes<<", rollback="<<rollback<<", backup="<<backups<<"\n";
 }
 // System wrapper: trusted package/service sweep is called only after backup
 // and durable intent; no automatic retry or unsupported live OS rollback.
 for(int mode=0;mode<10;++mode){int safe=0,diagnose=0,backup=0,receipt=0,repair=0,online=0;std::string input=mode==1?"LOCAL\nCANCEL\n":mode>=7?"ONLINE\nBACKUP\n":"LOCAL\nBACKUP\n";std::istringstream in(input);std::ostringstream out;
  auto rc=executeSystemMaintenanceCycle(in,out,{[&]{++safe;return mode!=2;},[&](bool net){++diagnose;online+=net;if(net&&mode>=8)throw std::runtime_error("optional online failure");if(!net&&online&&mode==9)throw std::runtime_error("local failure");return "Synthetic system evidence";},[&]()->std::optional<std::string>{++backup;return mode==3?std::nullopt:std::optional<std::string>("verified fixture backup");},[&](const std::string&){++receipt;return !(mode==4&&receipt==1)&&!(mode==6&&receipt==2);},[&]{++repair;check(backup==1&&receipt==1);return mode==5?1:0;}});
  check(repair==(mode==0||mode==5||mode==6||mode==7||mode==8?1:0));check((rc==0)==(mode==0||mode==7||mode==8));check(online==(mode>=7?1:0));if(repair)check(receipt==2&&diagnose>=2);
 }
 // Exercise the actual nested package, service and final verification engines.
 // A real file preimage stands in for the isolated package configuration;
 // snapshot authorization and privileged mutation remain injected fixtures.
 for(int mode=0;mode<5;++mode){
  char tmp[]="/tmp/syspulse-system-cycle-XXXXXX";check(mkdtemp(tmp)!=nullptr);
  struct Cleanup{fs::path p;~Cleanup(){std::error_code e;fs::remove_all(p,e);}} cleanup{tmp};
  const auto target=cleanup.p/"package-state",backup=cleanup.p/"preimage";write(target,"inconsistent\n");
  std::array<AudioUnitState,repairServiceCount> units;
  for(unsigned i=0;i<repairServiceCount;++i){auto& u=units[i];u.id=audioRepairUnit(i);u.load="loaded";u.active="active";u.sub="running";u.result="success";u.enabled="enabled";u.fragment=std::string("/usr/lib/systemd/")+(repairServiceSystem(i)?"system/":"user/")+u.id;u.invocation="0123456789abcdef0123456789abcdef";u.needReload="no";u.pid=100+i;}
  constexpr unsigned faultSlot=8;auto& fault=units[faultSlot];fault.active="failed";fault.sub="failed";fault.result="exit-code";fault.pid=0;
  const auto nativePlan=packageRecoveryPlan({0,false,"1 upgraded, 0 newly installed, 0 to remove and 0 not upgraded.\nInst demo [1] (2 stable [amd64])\nConf demo (2 stable [amd64])\n"});check(nativePlan.has_value());
  int packageWrites=0,serviceWrites=0,serviceVisits=0,receiptCount=0,finalReads=0,onlineCalls=0;bool packagePending=false,servicePending=false;
  std::istringstream in(mode==4?"ONLINE\nBACKUP\nREPAIR\nNEXT\nRECOVER\n":"LOCAL\nBACKUP\nREPAIR\nNEXT\nRECOVER\n");std::ostringstream out;
  auto safe=[] {return true;};
  auto packageStage=[&]{return executePackageRecovery(*nativePlan,in,out,{safe,[&]{return nativePlan;},[&](const PackageRecoveryPlan&){packagePending=true;write(cleanup.p/"package-intent","pending");return true;},[&](const std::string& token){check(token==nativePlan->token&&read(backup)=="inconsistent\n"&&packagePending);++packageWrites;write(target,"consistent\n");return mode!=1;},[&]{return read(target)=="consistent\n"&&mode!=2;},[&]{packagePending=false;return true;}});};
  auto serviceStage=[&](unsigned slot){++serviceVisits;if(slot!=faultSlot)return 3;const auto before=units[slot];return executeAudioRepair(slot,before,in,out,{safe,[&]{return std::optional<AudioUnitState>(units[slot]);},[&]{servicePending=true;return true;},[&]{++serviceWrites;check(!packagePending&&servicePending);auto& u=units[slot];u.active="active";u.sub="running";u.result="success";u.pid=999;u.invocation="abcdef0123456789abcdef0123456789";return true;},[]{},[&]{servicePending=false;return true;}});};
  auto repair=[&]{auto r=executeRepairSweep(in,out,packageStage,serviceStage);if(r)return r;return verifyRepairSweepOutcome(out,safe,[&]{return read(target)=="consistent\n";},[&](unsigned slot)->std::optional<AudioUnitState>{auto state=units[slot];++finalReads;if(mode==3&&slot==faultSlot&&finalReads>static_cast<int>(repairServiceCount))++state.pid;return state;},[]{},[&](unsigned slot){return slot==faultSlot;})?0:1;};
  const auto rc=executeSystemMaintenanceCycle(in,out,{safe,[&](bool online){if(!online)return std::string("Packages: REVIEW; native inspection needed.\nSystem services: REVIEW; native inspection needed.\n");++onlineCalls;AnonymousPanel panel{};panel[1]=std::set<unsigned>{3,2};panel[2]=std::set<unsigned>{3,2};const std::string report="Packages: REVIEW\nSystem services: REVIEW\n";auto resolution=resolveAdvisoryPlan(report,panel,{});check(resolution.plan.accepted==2);return advisoryResolutionReport(report,panel,resolution);},[&]()->std::optional<std::string>{BackupReview r;if(!r.prepare(target,backup))return {};const auto b=r.apply();return b.published&&b.durable?std::optional<std::string>(b.sha256):std::nullopt;},[&](const std::string& text){write(cleanup.p/("cycle-receipt-"+std::to_string(++receiptCount)),text);return true;},repair});
  check((rc==0)==(mode==0||mode==4));check(packageWrites==1&&receiptCount==2);check(serviceWrites==(mode==1||mode==2?0:1));check(serviceVisits==(mode==1||mode==2?0:static_cast<int>(repairServiceCount)));check(packagePending==(mode==1||mode==2));check(!servicePending);check(onlineCalls==(mode==4?1:0));check(read(backup)=="inconsistent\n");check(finalReads==(mode==1||mode==2?0:mode==3?static_cast<int>(repairServiceCount)+9:2*static_cast<int>(repairServiceCount)));
  std::cout<<"Nested system fixture "<<mode<<" result "<<rc<<", package writes="<<packageWrites<<", service visits="<<serviceVisits<<"\n";
 }
 std::cout<<checks<<" coordinated maintenance assertions passed (real backup/restore files, simulated setting and privileged adapters).\n";
}
