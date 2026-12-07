// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/desktop.hpp"
#include "syspulse/native/report_pdf.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <cstdlib>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>
namespace fs=std::filesystem;
using namespace syspulse::native;
namespace {int injection=0;bool injected=false;unsigned checks=0;
void require(bool b,const char* msg){++checks;if(!b){std::cerr<<msg<<'\n';std::exit(1);}}
std::string read(const fs::path& p){std::ifstream f(p,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
}
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd){struct stat st{};
 if(injection&&!injected&&!fstat(fd,&st)&&((injection==3&&S_ISDIR(st.st_mode))||(injection!=3&&S_ISREG(st.st_mode)))){
  injected=true;
  if(injection==1){require(pwrite(fd,"!",1,0)==1,"inject byte change");}
  if(injection==2){for(const auto& e:fs::directory_iterator(".")){auto name=e.path().filename().string();if(name.rfind(".SysPulse-health-",0)==0){fs::rename(e.path(),"pinned-original");std::ofstream(e.path())<<"unrelated replacement";break;}}}
  if(injection==3){for(const auto& e:fs::directory_iterator(".")){if(e.path().filename().string().rfind("SysPulse-health-",0)==0){std::fstream f(e.path(),std::ios::in|std::ios::out|std::ios::binary);f.put('!');break;}}}
  if(injection==4){require(chmod(".",0777)==0,"inject directory permissions");}
 }
 return __real_fsync(fd);
}
int main(){if(!getuid())return 77;char tmp[]="/tmp/sp-report-publication-XXXXXX";const auto* p=mkdtemp(tmp);require(p&&chdir(p)==0,"fixture directory");
 const std::string text="Read-only evidence\n";
 for(auto format:{ReportFormat::Text,ReportFormat::Pdf}){if(format==ReportFormat::Pdf&&!pdfReportAvailable())continue;
  injection=1;injected=false;auto result=exportHealthReport(text,format);require(injected&&!result.published&&!result.durable,"reject private staged byte corruption");require(fs::is_empty("."),"remove owned failed stage");
  injection=2;injected=false;result=exportHealthReport(text,format);require(injected&&!result.published&&!result.durable,"reject staging substitution");bool found=false;for(const auto& e:fs::directory_iterator(".")){if(e.path().filename().string().rfind(".SysPulse-health-",0)==0){require(read(e.path())=="unrelated replacement","retain unrelated replacement");found=true;}}require(found&&fs::exists("pinned-original"),"both files preserved");for(const auto& e:fs::directory_iterator("."))fs::remove(e.path());
  injection=3;injected=false;result=exportHealthReport(text,format);require(injected&&!result.durable&&!result.published,"post-publication corruption not acknowledged");require(!result.path.empty()&&fs::exists(result.path),"uncertain public name retained");fs::remove(result.path);
  injection=4;injected=false;result=exportHealthReport(text,format);require(injected&&!result.published&&!result.durable,"directory permission drift denied");require(chmod(".",0700)==0,"restore fixture permissions");require(fs::is_empty("."),"no private report published");
  require(chmod(".",0777)==0,"shared directory");injection=1;injected=false;result=exportSharedHealthReport(text,format);require(injected&&!result.published&&!result.durable,"shared byte corruption not acknowledged");require(!result.path.empty()&&fs::exists(result.path),"uncertain shared file retained");fs::remove(result.path);require(chmod(".",0700)==0,"restore private folder");
  injection=0;result=exportHealthReport(text,format);require(result.published&&result.durable,"normal export still works");fs::remove(result.path);
 }
 require(chdir("/")==0&&rmdir(p)==0,"cleanup");std::cout<<checks<<" report publication checks passed\n";
}
