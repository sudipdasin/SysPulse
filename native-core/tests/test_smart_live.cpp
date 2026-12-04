// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/smart_live.hpp"
#include <iostream>
#include <cstdlib>
using namespace syspulse::native;
unsigned checks=0;void ck(bool ok,const char* why){++checks;if(!ok){std::cerr<<why<<'\n';std::exit(1);}}
int main(){
 for(auto s:{"sda","sdzz","sdaaaa","nvme0n1","nvme123n999"})ck(smartDiskName(s),"whole disk");
 for(auto s:{"","sda1","/dev/sda","../sda","sd","sda;id","sda\n","nvme0","nvme0n1p1","nvme00n1","nvme0n0","nvme0n01","nvme0n1234567","loop0","dm-0","mmcblk0","-H","sdA","sdabcde"}){ck(!smartDiskName(s),"reject name");ck(smartReadArguments(s).empty(),"no command for invalid name");}
 ck(smartReadArguments("sda")==std::vector<std::string>({"/usr/sbin/smartctl","-j","-H","-A","-d","sat","-n","standby,3,5","/dev/sda"}),"exact SATA command");
 ck(smartReadArguments("nvme0n1")==std::vector<std::string>({"/usr/sbin/smartctl","-j","-H","-A","-d","nvme","/dev/nvme0n1"}),"exact NVMe command");
 for(unsigned rc=0;rc<256;++rc){auto data="{\"smartctl\":{\"exit_status\":"+std::to_string(rc)+"},\"smart_status\":{\"passed\":true},\"serial_number\":\"PRIVATE\"}";auto report=smartLiveAssessment(data,rc);ck(report.find("PRIVATE")==report.npos,"privacy");ck(report.find(rc&0x18?"Critical":rc&0xe0?"warning":rc&7?"Unknown":"snapshot passed")!=report.npos,"status masks");}
 for(unsigned code:{3u,5u}){auto conflict="{\"smartctl\":{\"exit_status\":8},\"smart_status\":{\"passed\":false},\"serial_number\":\"PRIVATE\"}";auto report=smartLiveAssessment(conflict,code);ck(report.find("Unknown")!=report.npos&&report.find("Critical")==report.npos&&report.find("PRIVATE")==report.npos,"standby sentinel cannot assert health");}
 ck(smartLiveAssessment("{}",0).find("Unknown")!=std::string::npos,"unknown");ck(smartLiveAssessment("{}",0,true).find("Unknown")!=std::string::npos,"capped");ck(smartLiveReport("../sda").find("Invalid whole-disk")!=std::string::npos,"invalid live admission");
 std::cout<<checks<<" live SMART routing and report checks passed\n";
}
