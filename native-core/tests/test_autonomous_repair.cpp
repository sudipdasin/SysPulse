// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/autonomous_repair.hpp"
#include <iostream>
#include <sstream>
#include <stdexcept>
#include "syspulse/native/admin_session.hpp"
#include <unistd.h>
using namespace syspulse::native;
std::string fixture(unsigned i){std::string u=audioRepairUnit(i);return "Id="+u+"\nLoadState=loaded\nActiveState=failed\nSubState=failed\nResult=exit-code\nUnitFileState=enabled\nFragmentPath=/usr/lib/systemd/"+std::string(repairServiceSystem(i)?"system/":"user/")+u+"\nDropInPaths=\nInvocationID=0123456789abcdef0123456789abcdef\nJob=\nNeedDaemonReload=no\nMainPID=0\n";}
int main(){unsigned n=0;auto check=[&](bool b){if(!b)throw std::runtime_error("assertion "+std::to_string(n+1));++n;};
check(!audioRepairUnit(repairServiceCount));
for(unsigned slot=0;slot<repairServiceCount;++slot){auto s=*parseAudioUnitState(slot,fixture(slot));check(repairServiceDisposition(slot,s)==ServiceDisposition::Eligible);
for(auto active:{"activating","deactivating","reloading","unknown","inactive"}){auto t=s;t.active=active;check(repairServiceDisposition(slot,t)==ServiceDisposition::Unresolved);}
auto t=s;t.active="inactive";t.sub="dead";t.result="success";t.enabled="disabled";check(repairServiceDisposition(slot,t)==ServiceDisposition::NoEligibleFault);t.job="123";check(repairServiceDisposition(slot,t)==ServiceDisposition::Unresolved);t.job="";t.enabled="enabled";check(repairServiceDisposition(slot,t)==ServiceDisposition::Unresolved);
t.load="not-found";t.fragment="";check(repairServiceDisposition(slot,t)==ServiceDisposition::NoEligibleFault);t.pid=1;check(repairServiceDisposition(slot,t)==ServiceDisposition::Unresolved);}

for(unsigned slot=0;slot<repairServiceCount;++slot){auto raw=fixture(slot);auto p=parseAudioUnitState(slot,raw);check(p&&eligibleAudioRepair(slot,*p));auto before=*p;auto good=before;good.active="active";good.sub="running";good.result="success";good.pid=1234;good.invocation="abcdef0123456789abcdef0123456789";check(verifiedAudioRepair(slot,before,good,good));
for(auto suffix:{"\n","MainPID=0\n","Unexpected=yes\n","x\n"}){check(!parseAudioUnitState(slot,raw+suffix));}check(!parseAudioUnitState(slot,raw.substr(0,raw.size()-1)));check(!parseAudioUnitState((slot+1)%repairServiceCount,raw));check(!parseAudioUnitState(slot,raw+std::string("\0",1)));check(!parseAudioUnitState(slot,std::string(4097,'x')));
for(unsigned mask=0;mask<1024;++mask){auto a=before;if(mask&1)a.active="inactive";if(mask&2)a.sub="auto-restart";if(mask&4)a.result="start-limit-hit";if(mask&8)a.enabled="disabled";if(mask&16)a.fragment="/tmp/override";if(mask&32)a.dropins="override.conf";if(mask&64)a.job="13";if(mask&128)a.needReload="yes";if(mask&256)a.pid=1;if(mask&512)a.invocation=std::string(32,'0');check(eligibleAudioRepair(slot,a)==(mask==0));}
for(unsigned mask=0;mask<256;++mask){auto a=good,b=good;if(mask&1)b.active="failed";if(mask&2)b.pid++;if(mask&4)b.invocation=before.invocation;if(mask&8)a.result="exit-code";if(mask&16)a.sub="exited";if(mask&32)b.dropins="x";if(mask&64)b.job="12";if(mask&128)a.needReload="yes";check(verifiedAudioRepair(slot,before,a,b)==(mask==0));}
for(int mode=0;mode<15;++mode){int safe=0,reads=0,intents=0,starts=0,waits=0,closes=0;std::istringstream in(mode==1?"NO\n":mode==2?"RECOVER":"RECOVER\n");std::ostringstream out;
auto rc=executeAudioRepair(slot,before,in,out,{[&]{++safe;return !(mode==3&&safe==1)&&!(mode==4&&safe==2)&&!(mode==7&&safe==3)&&!(mode==12&&safe==4);},[&]()->std::optional<AudioUnitState>{++reads;if(mode==5&&reads==1)return {};if(mode==8&&reads==2)return {};if(mode==14&&reads==1)throw std::runtime_error("probe");if(reads<=2)return before;if(mode==10&&reads==3)return {};if(mode==11&&reads==4){auto bad=good;bad.pid++;return bad;}return good;},[&]{++intents;return mode!=6;},[&]{++starts;return mode!=9;},[&]{++waits;},[&]{++closes;return mode!=13;}});
check(rc==(mode==0?0:1));check(starts==(mode==0||(mode>=9&&mode<=13)?1:0));check(closes==(mode==0||mode==13?1:0));check(intents<=1&&starts<=1&&waits<=1&&closes<=1);}
}
for(unsigned slot=0;slot<repairServiceCount;++slot){auto state=parseAudioUnitState(slot,fixture(slot));check(state.has_value());auto token=stockServiceRecoveryToken(slot,*state);check(token.has_value()==repairServiceSystem(slot));if(token){check(stockServiceRecoverySlot(*token)==slot);auto frame=encodeAdminRequest({Operation::RecoverStockSystemService,*token});check(frame&&parseAdminRequest(*frame).has_value());auto altered=*state;altered.invocation="abcdef0123456789abcdef0123456789";check(stockServiceRecoveryToken(slot,altered)!=token);altered=*state;altered.dropins="/etc/systemd/system/override.conf";check(!stockServiceRecoveryToken(slot,altered));altered=*state;altered.fragment="/usr/lib/systemd/user/"+altered.id;check(!stockServiceRecoveryToken(slot,altered));}}
for(unsigned c=0;c<256;++c){std::string token(1,static_cast<char>(c));token+=":"+std::string(64,'a');check(stockServiceRecoverySlot(token).has_value()==(c>='4'&&c<='9'));}
for(auto bad:{"4:abc","5:../../x","6:abc","4;echo", "bluetooth.service"}){check(!stockServiceRecoverySlot(bad));check(!parseAdminRequest(std::string("recover-stock-service ")+bad));}
check(encodeAdminRequest({Operation::VerifyPackageRecovery,{}})==std::optional<std::string>("apt-recovery-health"));check(!parseAdminRequest("apt-recovery-health /tmp/evil"));check(!storageSensitive(Operation::VerifyPackageRecovery));
check(recoverStockSystemService("invalid").code==125);check(storageSensitive(Operation::ApplyAutonomousPackageRepair));
check(!parseAdminRequest("apt-autonomous-repair invalid"));check(encodeAdminRequest({Operation::ApplyAutonomousPackageRepair,std::string(64,'a')}).has_value());
const std::string kernelGood=R"({"MESSAGE":"kernel initialized","PRIORITY":"6","__CURSOR":"a"})" "\n",kernelBad=R"({"MESSAGE":"Buffer I/O error on dev sda","PRIORITY":"3","__CURSOR":"b"})" "\n";
check(repairKernelEvidenceSafe(kernelGood,std::nullopt));check(repairKernelEvidenceSafe(std::string{},kernelGood));check(!repairKernelEvidenceSafe(std::nullopt,kernelGood));check(!repairKernelEvidenceSafe(std::string{},std::string{}));check(!repairKernelEvidenceSafe(kernelBad,kernelGood));check(!repairKernelEvidenceSafe(std::string{},kernelBad));check(!repairKernelEvidenceSafe("bad json\n",kernelGood));check(storageSensitive(Operation::RecoverStockSystemService));
if(getuid()!=0){AdminSession admin;check(admin.execute({Operation::PreviewRepair,{}},false).code==125);check(!admin.connected());}
const std::string empty="0 upgraded, 0 newly installed, 0 to remove and 0 not upgraded.\n", good="1 upgraded, 0 newly installed, 0 to remove and 0 not upgraded.\nInst demo [1] (2 stable [amd64])\nConf demo (2 stable [amd64])\n";
auto reviewed=packageRecoveryPlan({0,false,good});check(reviewed.has_value());check(packageRecoveryPlan({0,false,empty+"Conf demo (2 stable [amd64])\n"}).has_value());
for(auto raw:{empty,good+"Remv bad [1]\n",good+"Purg bad [1]\n",good+"W: warning\n",good+"E: error\n",good+"Conf -bad (2)\n",good+"Conf demo\n",good+"Conf x;id (2)\n",good+"Conf demo (2)\x1b\n",good.substr(0,good.size()-1),std::string(15001,'x')})check(!packageRecoveryPlan({0,false,raw}));
check(!packageRecoveryPlan({100,false,good}));check(!packageRecoveryPlan({0,true,good}));auto excessive=empty;for(int i=0;i<65;++i)excessive+="Conf demo (2)\n";check(!packageRecoveryPlan({0,false,excessive}));
for(unsigned mask=0;mask<1024;++mask){int safety=0,previews=0,intents=0,applies=0,verifies=0,closes=0;std::istringstream in(mask&1?"NO\n":"REPAIR\n");std::ostringstream out;
 auto rc=executePackageRecovery(*reviewed,in,out,{[&]{++safety;return !(mask&2&&safety==1)&&!(mask&4&&safety==2)&&!(mask&32&&safety==3)&&!(mask&128&&safety==5);},[&]()->std::optional<PackageRecoveryPlan>{++previews;if((mask&8&&previews==1)||(mask&64&&previews==2))return {};return reviewed;},[&](const auto& plan){++intents;check(plan.token==reviewed->token);return !(mask&16);},[&](const auto& token){++applies;check(token==reviewed->token);return !(mask&256);},[&]{++verifies;return !(mask&512);},[&]{++closes;return true;}});
 check((rc==0)==(mask==0));check(applies==((mask&127)?0:1));check(intents<=1&&applies<=1&&verifies<=1&&closes<=1);check(closes==(mask==0?1:0));}
{int writes=0;std::istringstream in("REPAIR\n");std::ostringstream out;auto tampered=*reviewed;tampered.token=std::string(64,'f');check(executePackageRecovery(tampered,in,out,{[]{return true;},{},{},[&](const auto&){++writes;return true;},{},{}})==1);check(writes==0);}
for(int p:{0,1,2,3,4})for(int s:{0,1,2,3})for(bool consent:{false,true}){int pc=0,sc=0;std::istringstream in(consent?"NEXT\n":"NO\n");std::ostringstream out;auto rc=executeRepairSequence(in,out,[&]{++pc;return p;},[&]{++sc;return s;});check(pc==1);check(sc==((p==0||p==3)&&consent?1:0));check((rc==0)==((p==0||p==3)&&consent&&(s==0||s==3)));}
// Sweep failure injection: every slot is visited at most once, unknown is never success,
// and a refused or uncertain stage prevents any later action.
for(unsigned mask=0;mask<(1u<<repairServiceCount);++mask){std::vector<unsigned> slots;std::istringstream in("NEXT\n");std::ostringstream out;auto rc=executeRepairSweep(in,out,[]{return 3;},[&](unsigned slot){slots.push_back(slot);return mask&(1u<<slot)?4:0;});check((rc==0)==(mask==0));std::vector<unsigned> expected;for(auto slot:{8u,6u,4u,7u,5u,0u,1u,2u,3u,9u}){expected.push_back(slot);if(mask&(1u<<slot))break;}check(slots==expected);}
for(unsigned fail=0;fail<repairServiceCount;++fail){for(int status:{1,2,4,5}){unsigned calls=0;std::istringstream in("NEXT\n");std::ostringstream out;auto rc=executeRepairSweep(in,out,[]{return 0;},[&](unsigned){return calls++==fail?status:0;});check(rc==1);check(calls==fail+1);}}
for(int p:{1,2,4,5}){unsigned calls=0;std::istringstream in("NEXT\n");std::ostringstream out;check(executeRepairSweep(in,out,[&]{return p;},[&](unsigned){++calls;return 0;})==1);check(calls==0);}
{unsigned calls=0;std::istringstream in("NO\n");std::ostringstream out;check(executeRepairSweep(in,out,[]{return 3;},[&](unsigned){++calls;return 0;})==1);check(calls==0);}
// End-to-end closure must not report success after late service regressions.
for(unsigned slot=0;slot<repairServiceCount;++slot)for(unsigned mode=0;mode<8;++mode){
 std::ostringstream out;unsigned reads=0,checks=0,packages=0,waits=0;
 const auto healthy=[](unsigned k){auto st=*parseAudioUnitState(k,fixture(k));st.active="active";st.sub="running";st.result="success";st.pid=123;return st;};
 const bool ok=verifyRepairSweepOutcome(out,[&]{return ++checks!=2||mode!=1;},[&]{return ++packages!=2||mode!=2;},[&](unsigned k)->std::optional<AudioUnitState>{++reads;auto st=healthy(k);if(k==slot){if(mode==3&&reads>repairServiceCount)return {};if(mode==4&&reads>repairServiceCount)++st.pid;if(mode==5){st.active="inactive";st.sub="dead";st.pid=0;st.enabled="disabled";}if(mode==6)throw std::runtime_error("probe");if(mode==7&&reads<=repairServiceCount)st.active="failed";}return st;},[&]{++waits;},[&](unsigned k){return k==slot;});
 check(ok==(mode==0));check(reads<=2*repairServiceCount);check(waits<=1);check(checks<=2&&packages<=2);
}
// DNS cache transaction: actual mutator is deliberately injected here; live
// resolved and PolicyKit remain separate desktop acceptance requirements.
for(auto host:{"example.org","a-b.example.net","a1.b2"})check(validDnsHost(host));
for(auto host:{"","--help","https://example.org","example.org.","a..org","-x.org","x-.org","A.org","x.123","127.0.0.1","x.org;id","x.org\n","localhost"})check(!validDnsHost(host));
check(!validDnsHost(std::string(64,'x')+".org"));
auto resolver=*parseAudioUnitState(4,fixture(4));resolver.active="active";resolver.sub="running";resolver.result="success";resolver.pid=123;
auto dnsToken=dnsRecoveryToken("example.org",resolver);check(dnsToken&&validDnsRecoveryToken(*dnsToken));check(encodeAdminRequest({Operation::RecoverDnsCache,*dnsToken}).has_value());check(!parseAdminRequest("recover-dns-cache invalid"));check(!validDnsRecoveryToken(std::string(32,'0')+":example.org"));check(storageSensitive(Operation::RecoverDnsCache));check(recoverDnsCache("invalid").code==125);
for(int mode=0;mode<16;++mode){unsigned probes=0,reads=0,safes=0,intents=0,flushes=0,closes=0;std::istringstream in(mode==1?"NO\n":"FLUSH DNS\n");std::ostringstream out;
 auto rc=executeDnsRecovery("example.org",in,out,{[&]{++safes;return !(mode==2&&safes==1)&&!(mode==9&&safes==3)&&!(mode==14&&safes==4);},[&]()->std::optional<AudioUnitState>{++reads;if(mode==3&&reads==1)return {};auto state=resolver;if((mode==6&&reads==2)||(mode==13&&reads==4))state.pid++;return state;},[&]{++probes;if(mode==4)return DnsProbe::Resolved;if(mode==5&&probes==2)return DnsProbe::Unknown;if(mode==7&&probes==3)return DnsProbe::Resolved;if(mode==11&&probes==5)return DnsProbe::Failed;if(mode==12&&probes==6)return DnsProbe::Unknown;return probes<=4?DnsProbe::Failed:DnsProbe::Resolved;},[&](const std::string& token){++intents;check(token==*dnsToken);return mode!=8;},[&](const std::string& token){++flushes;check(token==*dnsToken);return mode!=10;},[]{},[&]{++closes;return mode!=15;}});
 check(rc==(mode==0?0:mode==4?3:1));check(flushes==((mode==0||mode>=10)?1:0));check(closes==((mode==0||mode==15)?1:0));check(intents<=1&&flushes<=1&&closes<=1);}
check(probeDnsHost("--help")==DnsProbe::Unknown);
std::cout<<n<<" autonomous service, package and sequence repair assertions passed\n";
}
