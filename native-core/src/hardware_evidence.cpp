// SPDX-License-Identifier: GPL-3.0-or-later
#include "syspulse/native/hardware_evidence.hpp"
#include <algorithm>
#include <charconv>
#include <iomanip>
#include <locale>
#include <sstream>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
namespace syspulse::native {
namespace {
std::string_view trim(std::string_view s){auto first=s.find_first_not_of(" \t\r\n");if(first==s.npos)return {};return s.substr(first,s.find_last_not_of(" \t\r\n")-first+1);}
std::string readSmall(const std::filesystem::path& p){int fd=open(p.c_str(),O_RDONLY|O_CLOEXEC|O_NONBLOCK);if(fd<0)return {};struct stat st{};char buf[129];ssize_t n=-1;if(!fstat(fd,&st)&&S_ISREG(st.st_mode))n=read(fd,buf,sizeof buf);close(fd);if(n<=0||n>=static_cast<ssize_t>(sizeof buf))return {};return std::string(trim(std::string_view(buf,static_cast<std::size_t>(n))));}
bool indexed(std::string_view s,std::string_view prefix,std::string_view suffix){if(s.size()<=prefix.size()+suffix.size()||s.substr(0,prefix.size())!=prefix||s.substr(s.size()-suffix.size())!=suffix)return false;auto digits=s.substr(prefix.size(),s.size()-prefix.size()-suffix.size());return digits.size()<=4&&std::all_of(digits.begin(),digits.end(),[](char c){return c>='0'&&c<='9';});}
void maxOf(std::optional<int>& target,int value){if(!target||value>*target)target=value;}
}
std::optional<int> parseMilliC(std::string_view s){s=trim(s);if(s.empty()||s.size()>8)return {};int n{};const auto r=std::from_chars(s.data(),s.data()+s.size(),n);if(r.ec!=std::errc{}||r.ptr!=s.data()+s.size()||n< -40000||n>150000)return {};return n;}
ThermalEvidence collectThermalEvidence(const std::filesystem::path& root){
    ThermalEvidence result;std::error_code ec;std::filesystem::directory_iterator it(root,ec),end;if(ec){result.incomplete=true;return result;}
    unsigned devices=0;
    for(;it!=end;it.increment(ec)){
        if(ec||++devices>128){result.incomplete=true;break;}
        auto p=it->path();if(!indexed(p.filename().string(),"hwmon",""))continue;
        auto driver=readSmall(p/"name");if(driver!="coretemp"&&driver!="k10temp")continue;
        std::error_code inner;std::filesystem::directory_iterator sensor(p,inner);unsigned entries=0;
        for(;sensor!=end;sensor.increment(inner)){
            if(inner||++entries>1024||result.readings>=128){result.incomplete=true;break;}
            auto file=sensor->path().filename().string();if(!indexed(file,"temp","_input"))continue;
            auto base=file.substr(0,file.size()-6);auto label=readSmall(p/(base+"_label"));
            bool control=driver=="k10temp"&&(label=="Tctl"||base=="temp1");
            if(driver=="k10temp"&&!control&&label!="Tdie"&&label.rfind("Tccd",0)!=0){result.incomplete=true;continue;}
            auto temp=parseMilliC(readSmall(p/file));if(!temp){result.incomplete=true;continue;}
            ++result.readings;maxOf(control?result.controlMilliC:result.hottestMilliC,*temp);
            // Only positive limits are admitted; zero represents an absent limit.
            int high=std::max(0,parseMilliC(readSmall(p/(base+"_max"))).value_or(0));
            int crit=std::max(0,parseMilliC(readSmall(p/(base+"_crit"))).value_or(0));
            if(high&&crit&&high>crit){result.incomplete=true;high=crit=0;}
            if(high||crit)++result.withLimits;
            if(crit&&*temp>=crit)++result.critical;else if(high&&*temp>=high)++result.warning;
        }
        if(inner)result.incomplete=true;
    }
    if(ec)result.incomplete=true;
    return result;
}
std::string thermalEvidenceReport(const ThermalEvidence& t){
    std::ostringstream out;out.imbue(std::locale::classic());out<<"CPU thermal evidence (read-only)\n";
    auto value=[&](const char* label,std::optional<int> n){out<<label<<": ";if(n)out<<std::fixed<<std::setprecision(1)<<*n/1000.0<<" C";else out<<"unknown";out<<'\n';};
    value("Highest supported CPU temperature",t.hottestMilliC);if(t.controlMilliC)value("AMD thermal control reading (may include offset)",t.controlMilliC);
    out<<"Readable channels: "<<t.readings<<"; with driver limits: "<<t.withLimits<<'\n';
    if(t.critical)out<<"PRIORITY REVIEW: CPU sensor at or above its critical limit. Reduce load and check cooling.\n";
    if(t.warning)out<<"REVIEW: CPU sensor at or above its high limit. Check cooling.\n";
    if(!t.critical&&!t.warning)out<<(t.readings&&t.withLimits==t.readings&&!t.incomplete?"No sampled channel crossed its reported limits; not a cooling guarantee.\n":"No complete thermal assessment available; missing limits or readings are unknown.\n");
    if(t.incomplete)out<<"Thermal collection incomplete or capped.\n";
    return out.str();
}
}
