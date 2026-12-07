// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/system_audit.hpp"
#include <cstdlib>
#include <iostream>
#include <random>
using namespace syspulse::native;
unsigned checks{};void check(bool b){++checks;if(!b){std::cerr<<"failed check "<<checks<<'\n';std::exit(1);}}
int main(){
 TuningCandidates c;inspectTuningConfig(c,"# vm.swappiness=7\nvm.swappiness=120\nvm.page-cluster=0\nvm.vfs_cache_pressure=75\nprivate.key=secret-path\n");inspectTuningConfig(c,"vm/swappiness=100 # comment\nvm.vfs_cache_pressure=50\nvm.page-cluster=0\n");
 std::array<std::optional<unsigned>,8> effective{};effective[0]=100;effective[1]=50;effective[2]=0;
 auto r=tuningConflictReport(c,effective);check(c.files==2&&!c.partial);check(c.values[0]==std::set<unsigned>({100,120}));check(c.values[2]==std::set<unsigned>({0}));check(r.find("vm.swappiness effective 100; conflicting candidates: 100 120")!=r.npos);check(r.find("vm.vfs_cache_pressure effective 50; conflicting candidates: 50 75")!=r.npos);check(r.find("secret-path")==r.npos);check(r.find("vm.dirty_bytes effective unknown")!=r.npos);
 inspectTuningConfig(c,"vm.swappiness=201\nvm.dirty_ratio=nan\n");check(c.partial&&c.values[0].size()==2);TuningCandidates bad;inspectTuningConfig(bad,std::string(32769,'x'));check(bad.partial&&bad.files==0);inspectTuningConfig(bad,std::string("vm.swappiness=10\0junk",21));check(bad.files==0);
 auto rows=selectedPackageAudit("libinput10\t1.25.0-1ubuntu3.7\tamd64\tii \nlibinput10\t1.25.0-1ubuntu3.7\ti386\tii \nlibinput10\t1.25.0-1ubuntu3.7\tamd64\tii \nbrave-browser\t1.94.121\tamd64\thi \nxfwm4\t1\tamd64\trc \nsecret\t1\tamd64\tii \n");check(rows.size()==3);check(rows[0].architecture=="amd64"&&rows[1].architecture=="i386");check(rows[2].held&&rows[2].name=="brave-browser");check(selectedPackageAudit("thunar\t1.2\t../../x\tii\n").empty());check(selectedPackageAudit(std::string(262145,'x')).empty());
 UsbPowerEvidence usb;observeUsbPower(usb,"on\n","active\n");observeUsbPower(usb,"auto","suspended");observeUsbPower(usb,"secret-value","bad-state");check(usb.devices==3&&usb.forcedOn==1&&usb.automatic==1&&usb.active==1&&usb.suspended==1&&usb.unknownPolicy==1&&usb.unknownRuntime==1);auto u=usbPowerEvidenceReport(usb);check(u.find("secret-value")==u.npos&&u.find("Suspension alone is not a fault")!=u.npos);for(unsigned i=0;i<150;++i)observeUsbPower(usb,"auto","active");check(usb.devices==128&&usb.partial);check(liveUsbPowerReport().find("USB runtime power evidence")!=std::string::npos);
 std::mt19937 rng(44);for(unsigned i=0;i<5000;++i){std::string x;for(unsigned j=0,n=rng()%256;j<n;++j)x+=char(rng()%256);TuningCandidates a;inspectTuningConfig(a,x);check(a.files<=1);check(selectedPackageAudit(x).size()<=64);}
 auto unit=failedUnitDetails("fixture.service loaded failed failed Secret description\nfixture.mount loaded failed failed Private path\nfixture.service loaded failed failed duplicate\nwarning line\n../../unsafe.service loaded failed failed payload\n");check(unit.find("2 recognized failed units")!=unit.npos);check(unit.find("fixture.service")!=unit.npos&&unit.find("fixture.mount")!=unit.npos);check(unit.find("2 unrecognized rows")!=unit.npos);check(unit.find("Secret description")==unit.npos&&unit.find("unsafe")==unit.npos);check(failedUnitDetails("")=="0 recognized failed units");check(failedUnitDetails(std::string(262145,'x'))=="unavailable or capped");
 std::cout<<checks<<" source-audit checks passed\n";
}
