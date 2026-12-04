// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/hardware_evidence.hpp"
#include <fstream>
#include <iostream>
#include <cstdlib>
#include <unistd.h>
using namespace syspulse::native;
unsigned count=0;void ck(bool b,const char* s){++count;if(!b){std::cerr<<s<<'\n';std::exit(1);}}
int main(){namespace fs=std::filesystem;char tmp[]="/tmp/sp-thermal-XXXXXX";ck(mkdtemp(tmp),"temp fixture");fs::path root(tmp);struct Cleanup{fs::path p;~Cleanup(){std::error_code e;fs::remove_all(p,e);}} cleanup{root};
 auto put=[&](const char* path,const char* value){auto p=root/path;fs::create_directories(p.parent_path());std::ofstream(p)<<value;};
 ck(parseMilliC(" 42000\n")==42000,"temperature units");ck(parseMilliC("-1000")==-1000,"signed");for(auto s:{"","1e4","9999999999999","150001","-40001","44.2","12 junk","+10"})ck(!parseMilliC(s),"invalid sensor");
 auto empty=collectThermalEvidence(root);ck(!empty.readings&&!empty.hottestMilliC,"unknown no sensor");
 put("hwmon0/name","coretemp\n");put("hwmon0/temp1_input","81000");put("hwmon0/temp1_max","80000");put("hwmon0/temp1_crit","100000");put("hwmon0/temp2_input","95000");put("hwmon0/temp2_crit","95000");
 put("hwmon1/name","k10temp");put("hwmon1/temp1_input","110000");put("hwmon1/temp1_label","Tctl");put("hwmon1/temp1_max","115000");put("hwmon1/temp2_input","60000");put("hwmon1/temp2_label","Tdie");
 put("hwmon2/name","amdgpu");put("hwmon2/temp1_input","149000");
 auto t=collectThermalEvidence(root);ck(t.readings==4&&t.hottestMilliC==95000&&t.controlMilliC==110000,"driver filtering and Tctl separation");ck(t.warning==1&&t.critical==1&&t.withLimits==3,"per-channel thresholds");auto text=thermalEvidenceReport(t);ck(text.find("PRIORITY REVIEW")!=text.npos&&text.find("95.0 C")!=text.npos&&text.find("may include offset")!=text.npos,"report evidence");
 put("hwmon0/temp1_max","120000");put("hwmon0/temp3_input","invalid");t=collectThermalEvidence(root);ck(t.incomplete&&t.warning==0&&t.critical==1,"contradictory and malformed");ck(thermalEvidenceReport(empty).find("unknown")!=text.npos,"unknown is not normal");
 for(int x=-40000;x<=150000;x+=17)ck(parseMilliC(std::to_string(x))==x,"bounded signed roundtrip");
 std::cout<<count<<" thermal evidence assertions passed\n";
}
