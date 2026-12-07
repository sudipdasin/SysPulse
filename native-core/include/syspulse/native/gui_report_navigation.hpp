// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace syspulse::native {
enum class ReportTone { Normal, Heading, Warning, Critical };
inline ReportTone reportTone(std::string_view s){
    if(s.rfind("[P0]",0)==0||s.rfind("CRITICAL:",0)==0||s.rfind("critical:",0)==0||s.rfind("Disposition: STORAGE MAINTENANCE HOLD",0)==0||s.rfind("HOLD:",0)==0)return ReportTone::Critical;
    if(s.rfind("[P1]",0)==0||s.rfind("warning:",0)==0||s.rfind("Missing evidence",0)==0)return ReportTone::Warning;
    if(s.rfind("01  PRIORITY",0)==0||s.rfind("02  RESOURCE",0)==0||s.rfind("03  COVERAGE",0)==0||s=="DIAGNOSTIC OVERVIEW"||s=="FULL LOCAL REPORT"||s=="FINAL LOCAL SYNTHESIS (rule-based)"||s=="STORAGE RECOVERY SAFETY"||s=="WHOLE-SYSTEM TRIAGE (bounded evidence; absence of flags is not proof of health)")return ReportTone::Heading;
    return ReportTone::Normal;
}
inline unsigned char reportFold(unsigned char c){return c>='A'&&c<='Z'?static_cast<unsigned char>(c+('a'-'A')):c;}
inline bool reportMatches(std::string_view row,std::string_view query){return !query.empty()&&std::search(row.begin(),row.end(),query.begin(),query.end(),[](unsigned char a,unsigned char b){return reportFold(a)==reportFold(b);})!=row.end();}
inline std::optional<std::size_t> nextReportPage(const std::vector<std::string>& rows,std::string_view query,std::size_t per,std::size_t current,bool includeCurrent=false){
    if(rows.empty()||query.empty()||!per)return {};
    const auto pages=(rows.size()-1)/per+1;current=std::min(current,pages-1);
    for(std::size_t i=0;i<pages;++i){const auto p=(current+i+(includeCurrent?0:1))%pages;const auto start=p*per;const auto end=start+std::min(per,rows.size()-start);for(auto j=start;j<end;++j)if(reportMatches(rows[j],query))return p;}
    return {};
}
}
