// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/desktop.hpp"
#include <iostream>
#include <cstdlib>
#include <set>
#include <fstream>
#include <sys/stat.h>
#include <unistd.h>
using namespace syspulse::native;
int count=0;void check(bool ok,const char* label){++count;if(!ok){std::cerr<<label<<'\n';std::exit(1);}}
int main(){std::set<std::string> paths;for(auto t:desktopTools()){check(std::string(t.path).rfind("/usr/bin/",0)==0,"absolute allowlist");check(paths.insert(t.path).second,"unique tool");}check(!desktopAvailable(999),"unknown tool");DesktopLauncher launcher;check(!launcher.launch(999),"reject unknown launch");if(!getuid())check(!launcher.launch(0),"root launch blocked");
    auto report=healthReport({}, {}, {});check(report.find("RAM available KiB: unknown")!=report.npos,"unknown RAM");check(report.find("CPU core rows: unknown")!=report.npos,"unknown CPU");
    HealthEvidence e{Memory{100,4,2,10},syspulse::triage::Counters{100,2}};Inspection i;i.processAvailable=true;i.processes.push_back({42,1,"PRIVATE-NAME",'S',0,1,{}});i.processTruncated=true;
    report=healthReport(e,{},i);check(report.find("RAM available KiB: 4")!=report.npos,"known RAM");check(report.find("critical:")!=report.npos,"triage reused");check(report.find("PRIVATE-NAME")==report.npos,"no process names");check(report.find("Process inventory incomplete (capped or unreadable rows).")!=report.npos,"partial inventory disclosed");
    check(!exportHealthReport("").published,"empty report refused");check(!exportHealthReport(std::string(192u*1024u+1,'x')).published,"oversized report refused");
    char originalCwd[4096]{};char reportDir[]="/tmp/syspulse-report-test-XXXXXX";
    if(getuid()){check(getcwd(originalCwd,sizeof originalCwd)!=nullptr&&mkdtemp(reportDir)!=nullptr,"private report fixture created");check(chdir(reportDir)==0,"private report fixture selected");}
    auto result=exportHealthReport(report);if(getuid()){check(result.published&&result.durable,"actual private report saved");char cwd[4096]{};check(getcwd(cwd,sizeof cwd)&&result.path.rfind(std::string(cwd)+"/SysPulse-health-",0)==0,"report saved in launch directory");struct stat st{};check(!lstat(result.path.c_str(),&st)&&S_ISREG(st.st_mode)&&(st.st_mode&0777)==0600,"report permissions");std::ifstream f(result.path);std::string content((std::istreambuf_iterator<char>(f)),{});check(content==report,"saved contents exact");auto second=exportHealthReport(report);check(second.published&&second.path!=result.path,"distinct no-overwrite reports");unlink(result.path.c_str());unlink(second.path.c_str());}else check(!result.published,"root export blocked");
    if(getuid()){
        std::string full(48u*1024u,'x');full+="\nHybrid report end\n";
        auto large=exportHealthReport(full);check(large.published&&large.durable,"full diagnostic report >16 KiB saved");
        std::ifstream largeFile(large.path);std::string largeText((std::istreambuf_iterator<char>(largeFile)),{});check(largeText==full,"full report exact contents");check(unlink(large.path.c_str())==0,"remove large report fixture");
        check(!savePrivateRepairReceipt(full).published,"receipt size cap unchanged");
        char old[4096]{};char dir[]="/tmp/sp43 shared-XXXXXX";
        check(getcwd(old,sizeof old)!=nullptr&&mkdtemp(dir)!=nullptr,"shared fixture created");
        check(chmod(dir,0777)==0&&chdir(dir)==0,"shared fixture opened");
        auto deny=exportHealthReport(report);check(!deny.published&&deny.needsSharedConsent,"shared export needs consent");
        auto receipt=savePrivateRepairReceipt("fixture recovery state\n");check(receipt.published&&receipt.durable&&receipt.path.find("/.syspulse-native-receipts/receipt-")!=receipt.path.npos,"internal receipt independent of shared export");
        struct stat st{};check(!lstat(receipt.path.c_str(),&st)&&S_ISREG(st.st_mode)&&(st.st_mode&0777)==0600,"private receipt permissions");
        check(unlink(receipt.path.c_str())==0,"remove fixture receipt");
        auto shared=exportSharedHealthReport(report);check(shared.published&&!shared.durable,"shared receipt not private durable evidence");
        std::ifstream f(shared.path);std::string content((std::istreambuf_iterator<char>(f)),{});check(content==report,"shared contents exact");
        check(unlink(shared.path.c_str())==0&&chdir(old)==0&&rmdir(dir)==0,"shared fixture removed");
    }
    if(getuid())check(chdir(originalCwd)==0&&rmdir(reportDir)==0,"private report fixture removed");
    std::cout<<count<<" desktop and report checks passed\n";
}
