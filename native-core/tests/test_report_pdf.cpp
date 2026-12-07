// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/report_pdf.hpp"
#include "syspulse/native/desktop.hpp"
#include <fstream>
#include <iostream>
#include <iterator>
#include <cstdlib>
#include <sys/stat.h>
#include <unistd.h>
using namespace syspulse::native;
namespace {int checks=0;void check(bool ok,const char* what){++checks;if(!ok){std::cerr<<what<<'\n';std::exit(1);}}
std::string read(const std::string& path){std::ifstream f(path,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
bool isPdf(const std::string& data){return data.rfind("%PDF-",0)==0&&data.find("%%EOF")!=data.npos;}}
int main(int argc,char** argv){
    if(!pdfReportAvailable())return 77;
    check(!renderReportPdf(""),"empty refused");check(!renderReportPdf(std::string(192u*1024u+1,'a')),"large refused");check(!renderReportPdf(std::string("a\0b",3)),"NUL refused");
    std::string text="DIAGNOSTIC OVERVIEW\n[P0] STORAGE HOLD\nRead-only evidence\nUnicode: café — 75 °C\n";
    for(int i=0;i<180;++i)text+="Line "+std::to_string(i)+": https://example.invalid/"+std::string(120,'x')+"\n";
    text+="FINAL MARKER\n";
    auto rendered=renderReportPdf(text);check(rendered&&isPdf(*rendered),"multipage PDF format");
    check(renderReportPdf("bad byte: \xff\x01").has_value(),"unsafe bytes visibly escaped");
    if(!getuid()){check(!exportHealthReport(text,ReportFormat::Pdf).published,"root denied");return 77;}
    if(argc==2){const auto input=read(argv[1]);check(!input.empty(),"sample loaded");auto result=exportHealthReport(input,ReportFormat::Pdf);check(result.published&&result.durable&&isPdf(read(result.path)),"sample saved");std::cout<<result.path<<'\n';return 0;}
    char cwd[4096]{};char folder[]="/tmp/syspulse-pdf-XXXXXX";check(getcwd(cwd,sizeof cwd)&&mkdtemp(folder)&&chdir(folder)==0,"private fixture");
    auto first=exportHealthReport(text,ReportFormat::Pdf),second=exportHealthReport(text,ReportFormat::Pdf);
    check(first.published&&first.durable&&isPdf(read(first.path)),"private PDF saved");check(first.path.size()>4&&first.path.substr(first.path.size()-4)==".pdf","extension");
    struct stat st{};check(!lstat(first.path.c_str(),&st)&&S_ISREG(st.st_mode)&&(st.st_mode&0777)==0600,"private mode");
    check(second.published&&second.path!=first.path,"no overwrite");check(unlink(first.path.c_str())==0&&unlink(second.path.c_str())==0,"remove private fixtures");
    check(chmod(folder,0777)==0,"shared fixture");auto denied=exportHealthReport(text,ReportFormat::Pdf);check(!denied.published&&denied.needsSharedConsent,"shared consent required");
    auto shared=exportSharedHealthReport(text,ReportFormat::Pdf);check(shared.published&&!shared.durable&&isPdf(read(shared.path)),"explicit shared PDF not private receipt");check(shared.path.substr(shared.path.size()-4)==".pdf","shared extension");
    check(unlink(shared.path.c_str())==0&&chdir(cwd)==0&&rmdir(folder)==0,"cleanup");std::cout<<checks<<" PDF export checks passed\n";
}
