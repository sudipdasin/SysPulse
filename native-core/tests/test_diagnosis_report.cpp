// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/diagnosis_report.hpp"
#include <iostream>
#include <stdexcept>
using namespace syspulse::native;
int main(){unsigned n=0;auto check=[&](bool b){if(!b)throw std::runtime_error("assertion "+std::to_string(n+1));++n;};
const std::string evidence=R"(Storage safety: HOLD - protect data
Filesystem: ext-family errors since check=0, read-write mounts observed
CRITICAL: ext-family errors since check=8999, read-write mounts observed
CRITICAL: ext-family errors since check=8999, read-write mounts observed
Root capacity: NO FLAG IN SAMPLE space; NO FLAG IN SAMPLE inodes; NO FLAG IN SAMPLE read-only root. Storage journal: I/O UNKNOWN, filesystem UNKNOWN, disk-health UNKNOWN.
CPU/RAM: NO FLAG IN SAMPLE memory pressure; OOM journal UNKNOWN; offline RAM and sustained CPU tests separate.
System services: REVIEW; user services: REVIEW. Inspect exact dependency and logs before restart.
System services: 1 failed-unit output rows (review exact units in Services). User services: 1 failed-unit output rows (review exact units in Services).
Packages: NO FLAG IN SAMPLE; review no-removal simulation before repair.
Cooling: NO FLAG IN SAMPLE; fan/cooling hardware requires physical check.
Graphics: 1 DRM card rows; journal UNKNOWN. Check driver, display and compositor separately.
Kernel: UNKNOWN; authentication/security: UNKNOWN; application crash: UNKNOWN.
RAM total KiB: 3909896
RAM available KiB: 1868208
Swap total KiB: 2345936
Swap used KiB: 483480
Root available bytes: 6215073792
CPU stall avg10: 1.75%
Memory stall avg10: 0.00%
I/O stall avg10: 0.08%
Held: example-browser:amd64 1.0
vm.swappiness effective 100; conflicting candidates: 100 120
Selected package local checksum verification: discrepancies or warnings in stdout; inspect locally before reinstall.
Report capped; some coverage omitted.
PRIVATE-DETAIL
)";
auto out=refinedDiagnosisOverview(evidence);auto has=[&](const char* s){return out.find(s)!=out.npos;};
check(has("STORAGE MAINTENANCE HOLD"));check(has("counter observed: 8999"));check(!has("17998"));check(has("[P0] Storage integrity"));check(has("[P1] Failed services"));check(out.find("[P0]")<out.find("[P1]"));check(has("Root available: 5.79 GiB; total not established"));check(has("RAM available: 1.78 GiB / 3.73 GiB (47.8%)"));check(has("Swap used: 0.46 GiB / 2.24 GiB (20.6%)"));check(has("CPU 1.75%; memory 0.00%; I/O 0.08%"));check(has("PSI is not utilization"));check(has("Root space: NO FLAG IN SAMPLE; inodes: NO FLAG IN SAMPLE; read-only root: NO FLAG IN SAMPLE"));check(has("Storage journal: I/O UNKNOWN; filesystem UNKNOWN; disk health UNKNOWN"));check(has("Memory headroom: NO FLAG IN SAMPLE; OOM journal: UNKNOWN"));check(has("Package audit: NO FLAG IN SAMPLE"));check(has("Package file verification reported discrepancies"));check(has("Held packages detected"));check(has("Conflicting sysctl"));check(has("Report completeness: original evidence truncated"));check(!has("PRIVATE-DETAIL"));check(!has("example-browser"));
out=refinedDiagnosisOverview("RAM total KiB: 10\nRAM available KiB: 11\nRoot available bytes: 10\nRoot total bytes: 9\nCPU stall avg10: 100.01%\n");check(has("RAM available: unknown"));check(has("Root available: unknown"));check(has("CPU unknown"));check(!has("STORAGE MAINTENANCE HOLD"));
out=refinedDiagnosisOverview("RAM total KiB: 1024\nRAM total KiB: 2048\nRAM available KiB: 256\nSwap total KiB: 0\nSwap used KiB: 0\n");check(has("RAM available: unknown"));check(has("Swap used: none configured"));
out=refinedDiagnosisOverview("System services: NO FLAG IN SAMPLE; user services: NO FLAG IN SAMPLE.\nSystem services: 0 failed-unit output rows.\n");check(has("Services: system NO FLAG IN SAMPLE; user NO FLAG IN SAMPLE"));
out=refinedDiagnosisOverview("Storage safety: UNKNOWN\nPersistent account recovery hold or unavailable private state\n");check(has("STORAGE MAINTENANCE HOLD"));
check(refinedDiagnosisOverview("").find("No clearance")!=out.npos);check(refinedDiagnosisOverview(std::string("a\0b",3)).find("No clearance")!=out.npos);check(refinedDiagnosisOverview(std::string(65537,'x')).find("No clearance")!=out.npos);
std::string longReport;for(int i=0;i<1800;++i)longReport+="Detail line 1234567890\n";longReport+="Coverage limits: final evidence\n";check(longReport.size()>16000&&longReport.size()<65536);check(boundedDiagnosisReport(longReport,false)==longReport);auto shortReport=boundedDiagnosisReport(longReport,true);check(shortReport.size()<=16000);check(shortReport.find("REPORT LIMIT REACHED")!=shortReport.npos);check(shortReport.find("final evidence")==shortReport.npos);auto capped=boundedDiagnosisReport(longReport+longReport,false);check(capped.size()<=65536);check(capped.find("REPORT LIMIT REACHED")!=capped.npos);check(boundedDiagnosisReport("abc\n",false)=="abc\n");
out=refinedDiagnosisOverview("XFCE extended status: REVIEW; configuration and functionality remain separate.\n");check(has("[P1] XFCE configuration references"));check(has("XFCE extended configuration: REVIEW"));
out=refinedDiagnosisOverview("XFCE extended status: UNKNOWN; configuration and functionality remain separate.\n");check(!has("[P1] XFCE configuration references"));check(has("XFCE extended configuration: UNKNOWN"));
std::cout<<n<<" refined diagnosis report assertions passed\n";}
